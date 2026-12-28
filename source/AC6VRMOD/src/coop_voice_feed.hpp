#pragma once
#include "coop_invite.hpp"
#include "voice_squad.hpp"
#include "voice_local_health.hpp"
#include <algorithm>
#include <chrono>
#include <mutex>
#include <span>

namespace ac6 {
// One local user per exchange. The simulation publishes owned values, never
// pointers to a lobby, garage panel or SDK. The audio thread only checks the
// current lease. No device, callback or SDK calls while this lock is held.
class VoiceFeed;
class VoiceAir;
// How loud the own voice goes out and the others come in, by their Steam numbers: seats move when somebody comes or goes.
struct VoiceLevels {
    struct One {std::uint64_t id{};float gain=1;};
    float own=1;
    std::array<One,3> others{};
    float of(std::uint64_t id) const {
        for(const auto& o:others) if(id && o.id==id) return o.gain;
        return 1;
    }
    std::array<float,3> slots(const VoiceRoom& room) const {return {of(room.peers[0]),of(room.peers[1]),of(room.peers[2])};}
};
class VoiceExchange {
    friend class VoiceFeed;
    friend class VoiceAir;
    using Id=VoiceSquad::Id;
    using Time=VoiceSquad::Time;
    using Clock=std::chrono::steady_clock;
    std::mutex mutex;
    Id serial{},owner{};
    Time observed{},healthSince{};
    Clock::time_point deadline{};
    std::optional<VoiceSquad> snapshot;
    std::array<Id,3> silent{};   // others whose radio is off: nothing is sent to them
    VoiceLevels loud;
    Id claim(){
        std::lock_guard lock(mutex);
        snapshot.reset();
        return owner=serial==UINT64_MAX?0:++serial;
    }
    void retire(Id key){
        std::lock_guard lock(mutex);
        if(key && key==owner){owner=0;snapshot.reset();}
    }
    bool store(Id& key,VoiceSquad& frame,Time accepted,bool newTick){
        std::lock_guard lock(mutex);
        if(!key || key!=owner) return false;
        const auto now=Clock::now();
        if(newTick){
            // A new Recovery can arrive after expiry but before the next
            // Present or the completion of a blocked capture. Never renew
            // the expired key. Compare and replace under the same lock.
            if(snapshot && (accepted-observed>=VoiceSquad::expiryNs || now>=deadline)){
                snapshot.reset();
                key=owner=serial==UINT64_MAX?0:++serial;
                if(!key) return false;
                frame.localActor=0;
            }
            // A down + revival can occur between observations. Keep the
            // three-second COM tail, but discard pre-restart AP and ACS.
            if(!snapshot || snapshot->localShutdown!=frame.localShutdown ||
               snapshot->down!=frame.down){
                healthSince=accepted;
                frame.health.reset();
            }
            observed=accepted;
            deadline=now+std::chrono::nanoseconds(VoiceSquad::expiryNs);
        }else if(observed!=accepted || !snapshot || now>=deadline) return false;
        if(frame.health && frame.health->timeNs<healthSince) frame.health.reset();
        frame.room.voiceLease=key;
        snapshot=frame;
        return true;
    }
    // The state of the own simulation, once per presented frame. A late frame closes the channel for as long as it is
    // late (valid()), but does not end the consent: the switch in the cabin stands where it stood.
    bool keep(Id key,VoiceSquad frame,Time now){
        std::lock_guard lock(mutex);
        if(!key || key!=owner || (snapshot && now<=observed)) return false;
        if(!snapshot || snapshot->localShutdown!=frame.localShutdown || snapshot->down!=frame.down) healthSince=now;
        if(frame.health && frame.health->timeNs<healthSince) frame.health.reset();
        observed=now;
        deadline=Clock::now()+std::chrono::nanoseconds(VoiceSquad::expiryNs);
        frame.room.voiceLease=key;
        snapshot=frame;
        return true;
    }
public:
    void mute(std::span<const Id> others){
        std::lock_guard lock(mutex);
        silent={};
        std::copy_n(others.begin(),std::min(others.size(),silent.size()),silent.begin());
    }
    void levels(const VoiceLevels& now){std::lock_guard lock(mutex);loud=now;}
    VoiceLevels levels(){std::lock_guard lock(mutex);return loud;}
    bool listens(Id peer){
        std::lock_guard lock(mutex);
        return std::find(silent.begin(),silent.end(),peer)==silent.end();
    }
    bool valid(Id key){
        std::lock_guard lock(mutex);
        return key && key==owner && snapshot && Clock::now()<deadline;
    }
    std::optional<VoiceSquad> frame(Time now){
        std::lock_guard lock(mutex);
        if(!owner || !snapshot || now<observed || now-observed>=VoiceSquad::expiryNs ||
           Clock::now()>=deadline) return {};
        auto output=*snapshot;
        output.frameNs=now;
        if(output.health && (output.health->timeNs>now ||
           now-output.health->timeNs>=VoiceDamage::Config{}.freshnessNs)) output.health.reset();
        return output;
    }
};
inline VoiceExchange& voiceExchange(){static VoiceExchange channel;return channel;}

// The voice of a squad in the air (coop_squadron.hpp): everybody who is in the same mission of the same lobby. Present
// thread, once per presented frame with its display time. One consent per lobby and mission; who comes or goes in
// between does not end it, leaving the mission or the squad does.
class VoiceAir {
    using Id=VoiceSquad::Id;
    using Time=VoiceSquad::Time;
    VoiceExchange& channel;
    VoiceRoom room{};
    Id lease{};
public:
    explicit VoiceAir(VoiceExchange& exchange=voiceExchange()):channel(exchange){}
    VoiceAir(const VoiceAir&)=delete;
    VoiceAir& operator=(const VoiceAir&)=delete;
    ~VoiceAir(){stop();}
    void stop(){
        if(lease) channel.retire(lease);
        lease=0;room={};
    }
    // `down` and `shutdown` (a number that only grows) of the own AC. False: nothing is on the air now.
    bool publish(VoiceRoom members,Time now,bool down,Id shutdown,Id actor=0,std::optional<VoiceSquad::Sample> sample={}){
        members.voiceLease=0;
        if(!members.sound() && !(down && members.alone())){stop();return false;}
        if(lease && !members.continues(room)) stop();
        room=members;
        if(!lease && !(lease=channel.claim())) return false;
        const auto frame=VoiceSquad::air(members,now,down,shutdown,actor,sample);
        return frame && channel.keep(lease,*frame,now);
    }
};

// One feed per deployed local participant. Observe only after an accepted
// host resolve or guest Recovery. Health updates cannot re-date that tick.
class VoiceFeed {
    template<class> friend class SteamGarage;
    using Time=VoiceSquad::Time;
    using Id=VoiceSquad::Id;
    using Sample=VoiceSquad::Sample;
    VoiceExchange& channel;
    VoiceLocalHealth local;
    CoopInvite::Entry entry{};
    VoiceRoom room{};
    Id lease{},tick{};
    Id lastActor{};
    std::optional<Sample> lastSample;
    Time stamp{},latest{};
    template<class Member>
    bool commit(const Member& member,Time now,bool status,Id actor,std::optional<Sample> health){
        const auto state=member.status();
        auto current=VoiceRoom::from(member.roster(),room.self,member.lobbyId());
        if(!current || *current!=room){stop();return false;}
        if(!state || !state->tick) return false;
        if(now<=0 || now<latest) return false;
        if(status ? state->tick<=tick : state->tick!=tick) return false;
        const auto observed=status?now:stamp;
        if(status){actor=lastActor;health=lastSample;}
        auto frame=VoiceSquad::from(member,room.self,now,observed,actor,health);
        if(!frame) return false;
        if(!channel.store(lease,*frame,observed,status)) return false;
        tick=state->tick;
        latest=now;
        stamp=observed;
        lastActor=frame->localActor;
        lastSample=frame->health;
        return true;
    }
    bool update(CoopInvite& gate,CoopInvite::Entry e,Time now,bool status,
                Id actor,std::optional<Sample> health){
        if(!lease || e!=entry) return false;
        if(gate.refresh(e)){
            if(auto* h=gate.host(e)) return commit(*h,now,status,actor,health);
            if(auto* g=gate.guest(e)) return commit(*g,now,status,actor,health);
        }
        stop();
        return false;
    }
public:
    explicit VoiceFeed(VoiceExchange& exchange=voiceExchange()):channel(exchange){}
    VoiceFeed(const VoiceFeed&)=delete;
    VoiceFeed& operator=(const VoiceFeed&)=delete;
    ~VoiceFeed(){stop();}
    void stop(){
        if(lease) channel.retire(lease);
        lease=tick=0;
        lastActor=0;lastSample.reset();
        stamp=latest=0;
        entry={};room={};
    }
    bool start(CoopInvite& gate,CoopInvite::Entry e,Id self){
        if(lease || !self || !e.room || !e.generation || !gate.refresh(e)) return false;
        std::optional<VoiceRoom> r;
        if(auto* h=gate.host(e);h && h->session().participant(0)==self)
            r=VoiceRoom::from(h->roster(),self,e.room);
        if(auto* g=gate.guest(e);g && g->localUser()==self)
            r=VoiceRoom::from(g->roster(),self,e.room);
        if(!r) return false;
        room=*r;entry=e;
        lease=channel.claim();
        return lease!=0;
    }
    bool observe(CoopInvite& gate,CoopInvite::Entry e,Time accepted){
        return update(gate,e,accepted,true,0,{});
    }
    // Use a local actor binding and capture key established independently
    // of the reading. Pass {} on a missed simulation observation.
    bool localHealth(CoopInvite& gate,CoopInvite::Entry e,Time now,Id actor,
                     VoiceLocalHealth::Stamp current,
                     const std::optional<VoiceLocalHealth::Reading>& reading){
        if(!lease || e!=entry || !tick || now<latest || !channel.valid(lease)) return false;
        auto result=local.observe({lease,room.self,actor},current,now,reading);
        return result.advance && health(gate,e,now,actor,result.sample);
    }
    bool health(CoopInvite& gate,CoopInvite::Entry e,Time now,Id actor,std::optional<Sample> sample){
        return update(gate,e,now,false,actor,sample);
    }
};
} // namespace ac6
