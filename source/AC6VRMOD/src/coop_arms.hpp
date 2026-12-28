#pragma once
#include "arm_trace_exchange.hpp"
#include "coop_control_wire.hpp"
#include "coop_streams.hpp"
#include "weapon_route.hpp"

namespace ac6::armtrace {
// Local simulation evidence only. Never decode this from a network packet.
// XInputTypeAExclusive denotes the verified, post-remap four-weapon path,
// not the mere availability of an XInput DLL or a stock Steam profile.
struct LocalControl {
    enum class Path { Unknown, Steam, XInputTypeAExclusive };
    CoopLobby::Id owner{},actor{};
    Time when{};
    Path path{};
    bool controllable{};
    Rigs rigs{};
    WeaponRoute weapons{};
};

// Single simulation owner for one accepted launch. Voice and control traffic
// have separate queues. The authenticated route supplies the sender identity.
class Endpoint {
    friend class Signals; // opt-in, equipment-bound path on the same simulation thread
    using Id=CoopLobby::Id;
    using Route=control::Route;
    const streams::Sortie sortie;
    const CoopInvite::Entry entry;
    Exchange& channel;
    const Exchange::Lease lease;
    streams::Arms arms;
    std::array<Id,3> generations{};
    std::optional<CoopLobby::Status> status;
    Time observed{};
    bool live=true;
    Id self() const {return sortie.voice().self;}
    bool route(const Route& r) const {
        return live && channel.owns(lease) && r.valid() && r.entry==entry && entry.room==sortie.lobby() &&
               r.local==self() && sortie.voice().slot(r.peer).has_value();
    }
    bool active(Id pilot,Time now) const {
        if(!live || !channel.owns(lease) || !status || !observed || now<observed || now-observed>=Link::expiry) return false;
        const auto& members=sortie.roster();
        for(unsigned i=0;i<members.count;++i)
            if(members.members[i]==pilot) return !(status->downMask&(1u<<i));
        return false;
    }
    template<class Member>
    bool sync(const Member& member,Time now){
        if(!live || !channel.owns(lease)) return false;
        if(!arms.refresh(streams::Sortie::from(member,self()))){
            stop();
            return false;
        }
        auto next=member.status();
        if(!next || !next->tick || now<=0 || now<observed || (status && next->tick<status->tick)) return false;
        // Date an accepted status only once, never every Present or poll.
        if(!status || status->tick!=next->tick){
            const auto& members=sortie.roster();
            if(next->downMask>>members.count) return false;
            // A late pose can be younger than the roster that authorized it.
            // Renewing the roster alone must not revive a pre-gap selection.
            const bool expired=status && now-observed>=Link::expiry;
            if(status) for(unsigned i=0;i<members.count;++i){
                if(expired || next->shutdown[i]!=status->shutdown[i] ||
                   ((next->downMask^status->downMask)&(1u<<i))){
                    if(members.members[i]==self()) channel.cancel(lease);
                    else arms.clearPose(members.members[i]);
                }
            }
            status=next;
            observed=now;
        }
        return *status==*next;
    }
public:
    Endpoint(const streams::Sortie& s,CoopInvite::Entry e,Exchange& c=armExchange())
        :sortie(s),entry(e),channel(c),lease(e.room==s.lobby() && e.generation?c.claim():0),arms(s){
        live=lease!=0;
    }
    Endpoint(const Endpoint&)=delete;
    ~Endpoint(){stop();}
    void stop(){
        live=false;
        channel.retire(lease);
        arms.refresh({});
    }
    // Pass the actual local channel event. The media generation is independent
    // of control message serials and must be agreed by the two endpoints.
    bool change(const Route& r,bool up){
        if(!route(r) || !arms.change({sortie,streams::Kind::Arms,r.peer,r.connection},up)) return false;
        generations[*sortie.voice().slot(r.peer)]=up?r.connection:0;
        return true;
    }
    Time requested() const {return channel.requested(lease);}
    // Call at the authenticated status update (even without a pending XR pair).
    template<class Member>
    bool observe(const Member& member,Time accepted){
        return sync(member,accepted);
    }
    template<class Member>
    bool stage(const Member& member,const LocalControl& local){
        const Time t=requested();
        if(!t || local.when!=t) return false;
        const bool allowed=local.owner==self() &&
            local.path==LocalControl::Path::XInputTypeAExclusive && local.controllable &&
            local.weapons.matches(sortie.roster(),self(),local.actor,t) &&
            active(self(),t) && member.status()==status &&
            streams::Sortie::from(member,self())==sortie;
        Session snapshot=allowed?Session::capture(member,self(),t,local.actor,true,local.rigs):Session{};
        return channel.stage(lease,t,snapshot);
    }
    // Use the same accepted pose for the local rig and outbound stream.
    template<class Member>
    Frame localPose(const Member& member,Time now){
        if(!live || !channel.owns(lease)) return {};
        if(!arms.refresh(streams::Sortie::from(member,self()))){stop();return {};}
        const auto sample=channel.result(lease);
        Frame pose{};
        // xrEndFrame can succeed before its predicted display timestamp.
        // Bound either clock skew by one trace gap without inventing a pose.
        if(active(self(),now) && member.status()==status && sample.when>0 &&
           std::abs(now-sample.when)<gap) pose=sample.pose;
        return pose;
    }
    // Full levels including OFF. Missing tracking retains the enabled mask.
    template<class Member,class Send>
    unsigned publish(const Member& member,Time now,Send&& send){
        if(!live || !channel.owns(lease)) return 0;
        const auto pose=localPose(member,now);
        return arms.publish(pose,send);
    }
    bool receive(const Route& r,streams::Input bytes,Time now){
        return route(r) && generations[*sortie.voice().slot(r.peer)]==r.connection &&
               active(r.peer,now) && arms.receive(r.peer,bytes,now);
    }
    Frame sample(Id sender,Time now,const Rigs& remoteRigs){
        return active(sender,now)?arms.sample(sender,now,remoteRigs):Frame{};
    }
};
} // namespace ac6::armtrace
