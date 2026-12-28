#pragma once
#include "arm_trace_wire.hpp"

namespace ac6::armtrace {
// Capture on the simulation thread. Hand off a value, never references to
// mutable lobby/rig data. The authenticated ID comes from the local adapter.
class Session {
    friend class Exchange;
    CoopLobby::Id epoch{}; // Local only. A new owner must toggle afresh.
    CoopLobby::Roster room{};
    CoopLobby::Id lobby{},local{},machine{};
    CoopLobby::Id solo{}; // sortie number of solo play, 0 in co-op
    Rigs arms{};
    Time time{};
    static Session capture(CoopLobby::Id roomId,std::optional<CoopLobby::Roster> roster,CoopLobby::Id member,
                           CoopLobby::Id self,Time displayTime,CoopLobby::Id vehicle,
                           bool controllable,const Rigs& rigs){
        if(!roomId || !controllable || self!=member || displayTime<=0 || !vehicle ||
           !rigs[0].valid() || !rigs[1].valid() || !Link{}.bind(roster,self)) return {};
        Session s;
        s.lobby=roomId;s.room=*roster;s.local=self;s.machine=vehicle;s.arms=rigs;s.time=displayTime;
        return s;
    }
public:
    // Solo play has no roster. The controlled AC and the sortie are the key.
    // One known arm is enough: Trace leaves an arm without a valid rig alone.
    static Session captureSolo(CoopLobby::Id vehicle,CoopLobby::Id sortie,Time displayTime,
                               bool controllable,const Rigs& rigs){
        if(!vehicle || !sortie || !controllable || displayTime<=0 || (!rigs[0].valid() && !rigs[1].valid())) return {};
        Session s;
        s.solo=sortie;s.machine=vehicle;s.arms=rigs;s.time=displayTime;
        return s;
    }
    static Session capture(const CoopLobby& host,CoopLobby::Id self,Time displayTime,
                           CoopLobby::Id vehicle,bool controllable,const Rigs& rigs){
        return capture(host.lobbyId(),host.roster(),host.session().participant(0),self,displayTime,vehicle,controllable,rigs);
    }
    static Session capture(const CoopGuest& guest,CoopLobby::Id self,Time displayTime,
                           CoopLobby::Id vehicle,bool controllable,const Rigs& rigs){
        return capture(guest.lobbyId(),guest.roster(),guest.localUser(),self,displayTime,vehicle,controllable,rigs);
    }
    bool current(Time t) const {return time && time==t;}
    const Rigs& rigs() const {return arms;}
    bool matches(const Session& prev) const {return epoch==prev.epoch && continues(prev);}
    // The same AC in the same sortie with the same arms. After a picture that was lost only the epoch is another one: what was
    // selected needs a fresh toggle then, and nothing else is let go.
    bool continues(const Session& prev) const {
        return lobby==prev.lobby && room==prev.room && local==prev.local && machine==prev.machine && solo==prev.solo &&
               arms[0].binding==prev.arms[0].binding && arms[1].binding==prev.arms[1].binding;
    }
};
} // namespace ac6::armtrace
