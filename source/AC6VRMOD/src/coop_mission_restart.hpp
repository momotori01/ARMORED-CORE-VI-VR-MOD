#pragma once
#include "coop_mission.hpp"
#include "coop_messages.hpp"

namespace ac6::coopwire {
// Capture the independently confirmed mission attempt at ignition completion.
// Retain the packet for retransmission, never stamp it with a later attempt.
inline Packet missionRestart(const CoopMission::Attempt& a,Id pilot,Id shutdown,Id press){
    auto p=detail::make(Kind::MissionRestart,a.lobby,a.session,a.sortie,press);
    detail::put(p,40,pilot);
    detail::put(p,48,shutdown);
    detail::put(p,56,a.mission);
    detail::put(p,64,a.number);
    return p;
}

// Authenticate sender via transport. The host must independently observe the
// completed press in this attempt and tick before it can enter the batch.
inline bool receiveMissionRestart(const CoopLobby& host,CoopMission& mission,Id sender,
                                  const CoopMission::Restart& verified,Input p){
    using detail::get;
    const auto& a=verified.attempt;
    if(!detail::check(p,Kind::MissionRestart,72) || p[5] || p[6] ||
       get(p,8)!=a.lobby || get(p,16)!=a.session || get(p,24)!=a.sortie ||
       get(p,32)!=verified.press || get(p,40)!=verified.pilot ||
       get(p,48)!=verified.shutdown || get(p,56)!=a.mission || get(p,64)!=a.number)
        return false;
    return mission.queueRestart(host,sender,verified);
}
} // namespace ac6::coopwire
