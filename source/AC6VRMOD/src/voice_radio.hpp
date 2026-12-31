#pragma once
#include "voice_link.hpp"
#include "voice_even.hpp"
#include "voice_echo.hpp"
#include "voice_clean.hpp"
#include "voice_loudness.hpp"
#include "master_volume.hpp"
#include <functional>
#include <memory>
#include <optional>

namespace ac6 {
enum class VoiceStage { Capture, Playback };
// One shutdown of the own AC, on the clock of the cabin: the breakup, the cut and the return of both voices go by it
// (RadioDown, VoiceTx), like the lamps of COM and MUTE. The switches never move.
struct VoicePower {
    XrTime stopped{};      // 0: the AC is up
    // `cabin`: when the cabin has seen the stop (EmergencyCamera), 0: its clock does not run. Then `waits` says whether it
    // is still to begin (a film), or this is a place without one.
    void step(XrTime now,bool down,XrTime cabin=0,bool waits=false){
        if(!down){stopped=0;return;}
        if(!stopped && now>0 && (cabin>0 || !waits)) stopped=cabin>0?(std::min)(cabin,now):now;
    }
    XrTime since(XrTime now) const {return stopped && now>stopped?now-stopped:0;}
};

// Only this object may access the two backends. No worker is needed in tests.
template<class Device,class Transport> class VoiceRadio {
    VoiceRoom room;
    VoiceLink link;
    std::unique_ptr<VoiceClean> clean;      // what the PC plays and the noise of the room do not go out with the own voice
    bool all{},rests{true}; // `all`: by all that the PC plays. Not: by the voices alone, which is what the radio knows by itself
    VoiceEcho echo;         // what the friends said and the own microphone hears again does not go back to them
    Device& device;
    Transport& transport;
    bool opened{},muted{},drainingMute{},hushed{};
    unsigned faults{};
    // What the device can do. Asked here: inside a lambda the compiler (19.50) takes every answer for no.
    using Consent=std::function<bool()>;
    static constexpr bool choosesMic=requires(Device& d,const Consent& c){d.openWhile(c,true);};
    static constexpr bool asksWhile=requires(Device& d,const Consent& c){d.openWhile(c);};
    static constexpr bool hearsPc=requires(Device& d,std::span<float> s){d.rendered(s);d.plays();d.taken();};
    // The lobby's part (VoiceStatus::lobby): the microphone comes and goes while the headphones go on.
    static constexpr unsigned again=250;    // five seconds, then a missing microphone is asked for once more
    bool mic{},wanted{};
    unsigned dry{},wait{};
    uint8_t chimed{};
    VoiceChime chime;
    VoiceGain whole;        // the lever right of COM: over all that comes out here, never over what goes out
    VoiceSpeakers bell;     // they come out of the same speakers as the voices
    VoiceGain tones;        // and for the tones of COM, which are sounds of the game, the volume settings of the game as well
    VoiceCeiling ceiling;   // after them: nothing leaves here that is louder than voiceloud::kMost
    float sent{};
    // Whether this tick has a microphone. Asks Windows only when the wish changes, and now and then for a missing one.
    bool microphone(const VoiceStatus& s){
        if(!s.lobby) return true;
        const bool want=!s.listen;
        if constexpr(requires { device.microphone(true); }){
            if(want!=wanted || (want && !mic && ++wait>=again)){
                wanted=want;
                wait=dry=0;
                mic=device.microphone(want);
            }
        }else{wanted=want;mic=want;}
        return mic;
    }
    // Before anything else is done to the own voice. The microphone was closed, or the sound comes from elsewhere: it is learned anew.
    void purify(VoiceLink::Mono& in,bool open,bool captured){
        if constexpr(hearsPc){
            if(!open){if(!rests) clean->reset();rests=true;all=false;return;}
            rests=false;
            std::array<float,2*2400> part;
            size_t n=0;
            for(int i=0;i<8 && (n=device.rendered(part))!=0;++i){
                if(!all) clean->reset();
                all=true;
                clean->played(std::span<const float>(part).first(n));
                if(n<part.size()) break;
            }
            if(all && !device.plays()){all=false;clean->reset();}
            if(captured) clean->apply(in,device.taken());
        }
    }
    bool available() const {
        if constexpr(requires { device.available(); }) return device.available();
        else return true;
    }
public:
    VoiceRadio(VoiceRoom r,uint32_t first,Device& d,Transport& t):
        room(r),link(r,first),device(d),transport(t){
        if constexpr(hearsPc) clean=std::make_unique<VoiceClean>();
    }
    ~VoiceRadio(){stop();}
    VoiceRadio(const VoiceRadio&)=delete;
    // What is true now, for the lamps: the microphone is open, or it should be and there is none; how loud the own
    // voice goes out and each of the others comes in.
    bool open() const {return opened && mic;}
    bool missing() const {return opened && wanted && !mic;}
    VoiceFall fall() const {return opened?link.fall():VoiceFall::None;}
    bool cut() const {return opened && link.cut();}
    float ownLevel() const {return sent;}
    std::array<float,3> levels() const {return link.loudest();}
    void disconnectPeer(uint64_t user){link.disconnectPeer(user);}
    void stop(){
        if(!opened) return;
        opened=false;
        device.close();
        transport.close();
    }
    bool start(VoiceStatus s){return start(s,[]{return true;});}
    template<class StillActive>
    bool start(VoiceStatus s,StillActive active){
        if(!s.enabled || opened || !room.session || !room.self || !room.sortie ||
           !room.count || room.count>room.peers.size()) return false;
        for(unsigned i=0;i<room.count;++i)
            if(room.peers[i]==room.self || room.slot(room.peers[i])!=i) return false;
        if(!active() || !transport.open(room.self,std::span(room.peers).first(room.count))) return false;
        // Opening the channel can outlive the user's consent or the sortie.
        // Check the same activation immediately before acquiring the mic.
        const auto acquire=[&]{
            const auto still=[&]{return active() && transport.connected();};
            wanted=mic=!s.lobby || !s.listen;
            if constexpr(choosesMic){
                if(device.openWhile(still,mic)) return true;
                // No microphone, or Windows does not let the game have it: a lobby is heard all the same.
                return s.lobby && mic && still() && device.openWhile(still,mic=false);
            }else if constexpr(asksWhile) return device.openWhile(still);
            else return device.open();
        };
        if(!transport.connected() || !active() || !acquire()){transport.close();return false;}
        opened=true;
        muted=drainingMute=hushed=false;
        faults=dry=wait=0;
        chimed=s.chime;
        chime={};
        sent=0;
        if(!active() || !transport.connected()){stop();return false;}
        link.begin();
        return true;
    }
    template<class StillActive>
    bool tick(VoiceStatus s,StillActive active){
        return tick(s,active,[](VoiceStatus&,VoiceStage){return true;});
    }
    template<class StillActive,class Refresh>
    bool tick(VoiceStatus s,StillActive active,Refresh refresh){
        if(!opened || !s.enabled || !active() || !transport.connected()){stop();return false;}
        VoiceLink::Mono in{};
        const bool hasMic=microphone(s);
        bool captured=hasMic && device.read(in);
        if(!active() || !available() || !transport.connected() ||
           !refresh(s,VoiceStage::Capture)){stop();return false;}
        // The wish can have changed during the read: what was read then goes nowhere.
        if(s.lobby && s.listen) captured=false;
        // Even a partial read can contain samples. Keep the receive clock
        // and the down countdown running, but never send a failed read.
        if(!captured) in.fill(0);
        // A microphone that is open and gives nothing for half a second is none.
        if(s.lobby && hasMic){
            dry=captured?0:dry+1;
            if(dry>=25){
                if constexpr(requires { device.microphone(false); }) (void)device.microphone(false);
                voiceTally().trouble(VoiceTally::Trouble::Microphone);
                mic=false;
                wait=dry=0;
            }
        }
        VoiceLink::Packet packet{};
        const float raw=VoiceTally::loudest(in);
        purify(in,hasMic && !(s.lobby && s.listen),captured);
        const bool back=captured && echo.apply(in);
        const bool asked=hasMic && !(s.lobby && s.listen);
        const bool goes=link.transmit(in,s,packet);
        if(!active()){stop();return false;}
        const bool works=captured;
        captured=captured && goes;
        sent=0;
        if(captured) for(const float v:in) sent=std::max(sent,std::abs(v));
        for(unsigned i=0;captured && i<room.count;++i){
            if(!active()){stop();return false;}
            transport.send(room.peers[i],packet);
        }
        // Limit work per tick even when the incoming channel is flooded.
        bool caughtUp=false;
        for(int n=0;n<12;++n){
            if(!active()){stop();return false;}
            uint64_t peer{};
            size_t bytes=transport.receive(peer,packet);
            if(!bytes){caughtUp=true;break;}
            if(bytes==packet.size()) link.ingest(peer,packet);
        }
        VoiceLink::Stereo out{};
        if(!refresh(s,VoiceStage::Playback)){stop();return false;}
        // A full poll budget cannot prove the muted queue is empty. Keep
        // draining in bounded batches; never unmute the stale remainder.
        if(drainingMute || !(s.volume>0)){
            drainingMute=!caughtUp;
            s.volume=0;
        }
        // MUTE throws away what comes as it comes, so nothing waits however long it is on. Let go, the friends are heard
        // again as soon as the line is empty: never what they said before. The headphones stay in use, for the own tones.
        if(hushed || s.mute){hushed=s.mute || !caughtUp;s.mute=true;s.gains.fill(0);}
        s.idle=voiceloud::idle();
        link.mix(out,s);
        if(s.lobby && s.chime!=chimed){chimed=s.chime;chime.play(s.chimeKind);}
        const bool rings=chime.playing();
        whole.apply(out,mastervolume::gain()*voiceloud::kCall);
        VoiceLink::Stereo tone{};
        chime.add(tone);
        bell.apply(tone,s.place);
        tones.apply(tone,mastervolume::gain()*voiceloud::gameLevel.load(std::memory_order_relaxed));
        for(size_t i=0;rings && i<out.size();++i) out[i]+=tone[i];
        const float most=ceiling.apply(out);
        voiceloud::played.note(most);
        if(!active() || !transport.connected()){stop();return false;}
        // Zero VOL is receive-only mute. Drop queued speech once, keep
        // draining incoming packets, and leave the microphone independent.
        // The own tones are not the friends' voices: they tell of the microphone, and are heard all the same.
        bool played=true;
        if constexpr(requires { device.clearPlayback(); }){
            if(!(s.volume>0)){
                if(!muted && !device.clearPlayback()){stop();return false;}
                muted=true;
                if(rings) played=device.write(out);
            }else{
                muted=false;
                played=device.write(out);
            }
        }else played=device.write(out);
        echo.played(played && (s.volume>0 || rings)?std::span<const float>(out):std::span<const float>());
        if(clean && !all && mic){
            if(!played || !(s.volume>0 || rings)) out.fill(0);
            clean->played(out);
        }
        tally(s,asked,works,raw,most,played,back);
        if(!active() || !available()){stop();return false;}
        if((works || s.lobby) && played) faults=0;
        else if(++faults>=25){voiceTally().trouble(VoiceTally::Trouble::Unplayed);stop();return false;}
        return true;
    }
private:
    // One tick, for the log.
    void tally(const VoiceStatus& s,bool asked,bool works,float raw,float most,bool played,bool back){
        const auto counts=link.counted();
        const auto heard=link.loudest();
        const auto evened=link.evened();
        for(unsigned i=0;i<room.count;++i) voiceTally().friendly(room.peers[i],[&](VoiceNumbers::Friend& f){
            f.played+=counts[i].played;f.gaps+=counts[i].gaps;f.late+=counts[i].late;
            f.heard=(std::max)(f.heard,heard[i]);
            f.gain=s.gains[i];
            f.level=evened[i].level;f.lift=evened[i].gain;
        });
        voiceTally().note([&](VoiceNumbers& n){
            ++n.ticks;
            if(asked) ++(works?n.mic:n.none);
            n.back+=back;n.delay=echo.found()?echo.delay():0;n.path=echo.path();
            if(clean && works){
                const auto t=clean->took();
                n.source=all?2:1;n.echoes+=t.heard;n.echo+=t.before;n.rest+=t.after;
            }
            n.raw=(std::max)(n.raw,raw);
            n.out=(std::max)(n.out,sent);
            n.level=link.spoken().level;n.lift=link.spoken().gain;
            n.full+=!played;
            n.volume=s.volume;
            n.mute=s.mute;
            n.lever=mastervolume::gain();
            n.game=voiceloud::gameLevel.load(std::memory_order_relaxed);
            n.all=(std::max)(n.all,most);
        });
    }
};
} // namespace ac6
