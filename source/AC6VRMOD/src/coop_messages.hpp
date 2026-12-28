#pragma once
#include "coop_lobby.hpp"

// COOP control messages, separate from audio. Authenticate the sender using
// the transport before calling a receive function. No native struct casts.
namespace ac6::coopwire {
using Id=CoopSession::Id;
using Packet=std::array<std::uint8_t,80>;
using Input=std::span<const std::uint8_t>;
enum class Kind : std::uint8_t { Ready=1, Launch, Restart, Recovery, Garage, Resupply, SupplyStatus, MissionRestart, MissionProgress=9 };

namespace detail {
// 0..7 signature, version, type, flag/count, down mask, reserved.
// 8..39 lobby, session, plan, sequence. 40..79 type-specific payload.
inline void put(Packet& p,unsigned offset,Id value){
    for(unsigned i=0;i<8;++i) p[offset+i]=std::uint8_t(value>>(8*i));
}
inline Id get(Input p,unsigned offset){
    Id result{};
    for(unsigned i=0;i<8;++i) result|=Id(p[offset+i])<<(8*i);
    return result;
}
inline Packet make(Kind kind,Id lobby,Id session,Id plan,Id sequence){
    Packet p{'A','C','6',1,std::uint8_t(kind)};
    put(p,8,lobby);put(p,16,session);put(p,24,plan);put(p,32,sequence);
    return p;
}
inline bool check(Input p,Kind kind,unsigned end){
    if(p.size()!=Packet{}.size() || p[0]!='A' || p[1]!='C' || p[2]!='6' || p[3]!=1 ||
       p[4]!=std::uint8_t(kind) || p[7] || !get(p,8) || !get(p,24)) return false;
    for(unsigned i=end;i<p.size();++i) if(p[i]) return false;
    return true;
}
}

inline Packet ready(const CoopLobby::Request& vote,bool value){
    auto p=detail::make(Kind::Ready,vote.lobby,0,vote.plan,vote.sequence);
    p[5]=std::uint8_t(value);
    detail::put(p,40,vote.pilot);
    return p;
}
inline bool receiveReady(CoopLobby& host,Id sender,Input p){
    using detail::get;
    if(!detail::check(p,Kind::Ready,48) || p[5]>1 || p[6] || get(p,16)) return false;
    return host.ready(sender,{get(p,8),get(p,40),get(p,24),get(p,32)},p[5]!=0);
}

inline std::optional<Packet> launch(const CoopLobby& host){
    auto roster=host.roster();
    if(!roster) return {};
    auto p=detail::make(Kind::Launch,host.lobbyId(),roster->sessionId,roster->sortie,0);
    p[5]=std::uint8_t(roster->count);
    for(unsigned i=0;i<4;++i) detail::put(p,40+8*i,roster->members[i]);
    return p;
}
inline bool receiveLaunch(CoopGuest& guest,Id sender,Id expectedSession,Id expectedPlan,Input p){
    using detail::get;
    if(!detail::check(p,Kind::Launch,72) || p[6] || get(p,32)) return false;
    CoopLobby::Roster r{get(p,16),get(p,24),{},p[5]};
    for(unsigned i=0;i<4;++i) r.members[i]=get(p,40+8*i);
    return guest.accept(sender,get(p,8),expectedSession,expectedPlan,r);
}

inline Packet restart(Id lobby,const CoopLobby::Roster& r,Id pilot,Id shutdown,Id attempt){
    auto p=detail::make(Kind::Restart,lobby,r.sessionId,r.sortie,attempt);
    detail::put(p,40,pilot);
    detail::put(p,48,shutdown);
    return p;
}

// At most one completed attempt per pilot per host tick. Compare with the
// host's independent observation of the restart, then batch with local events.
class RestartInbox {
    std::array<CoopSession::Event,4> pending{};
    unsigned count{};
    Id room{},session{},sortie{};
public:
    bool receive(const CoopLobby& host,Id sender,Id verifiedAttempt,Input p){
        using detail::get;
        if(host.missionAttempt() || !detail::check(p,Kind::Restart,56) || p[5] || p[6] ||
           get(p,8)!=host.lobbyId() || !host.participant(sender,get(p,40),get(p,16),get(p,24)) ||
           !verifiedAttempt || get(p,32)!=verifiedAttempt) return false;
        auto* pilot=host.session().pilot(sender);
        if(!pilot || !pilot->down || get(p,48)!=pilot->shutdown ||
           verifiedAttempt<=pilot->lastAttempt) return false;
        if(room!=get(p,8) || session!=get(p,16) || sortie!=get(p,24)){
            count=0;
            room=get(p,8);session=get(p,16);sortie=get(p,24);
        }
        for(unsigned i=0;i<count;++i) if(pending[i].pilot==sender){
            if(verifiedAttempt<=pending[i].value) return false;
            pending[i].value=verifiedAttempt;
            return true;
        }
        if(count==pending.size()) return false;
        pending[count++]={CoopSession::Action::RestartComplete,sender,pilot->shutdown,verifiedAttempt};
        return true;
    }
    // Copy into the current host event batch. Clear after a successful resolve.
    std::span<const CoopSession::Event> events(const CoopLobby& host) const {
        auto r=host.roster();
        if(host.missionAttempt() || !r || host.lobbyId()!=room ||
           r->sessionId!=session || r->sortie!=sortie) return {};
        return {pending.data(),count};
    }
    void clear(){count=0;}
};

// An absolute snapshot allows a guest to skip a delayed intermediate down
// notification without spending a kit twice or reviving a later shutdown.
inline std::optional<Packet> recovery(const CoopLobby& host){
    auto r=host.roster();
    auto state=host.status();
    if(!r || !state) return {};
    auto p=detail::make(Kind::Recovery,host.lobbyId(),r->sessionId,r->sortie,state->tick);
    p[5]=std::uint8_t(r->count);
    p[6]=std::uint8_t(state->downMask);
    for(unsigned i=0;i<4;++i){
        if(state->kits[i]>65535) return {};
        detail::put(p,40+8*i,state->shutdown[i]);
        p[72+2*i]=std::uint8_t(state->kits[i]);
        p[73+2*i]=std::uint8_t(state->kits[i]>>8);
    }
    return p;
}
inline std::optional<CoopLobby::Status> readRecovery(const CoopGuest& guest,Input p,Kind kind){
    using detail::get;
    auto r=guest.roster();
    if(!r || !detail::check(p,kind,80) || p[5]!=r->count) return {};
    CoopLobby::Status state{get(p,32),{},{},p[6]};
    for(unsigned i=0;i<4;++i){
        state.shutdown[i]=get(p,40+8*i);
        state.kits[i]=unsigned(p[72+2*i])+(unsigned(p[73+2*i])<<8);
    }
    return state;
}
inline bool receiveRecovery(CoopGuest& guest,Id sender,Input p){
    using detail::get;
    auto state=readRecovery(guest,p,Kind::Recovery);
    return state && guest.apply(sender,get(p,8),get(p,16),get(p,24),*state);
}

// Build before the host clears its active roster.
inline std::optional<Packet> garage(const CoopLobby& host){
    auto r=host.roster();
    if(!r) return {};
    return detail::make(Kind::Garage,host.lobbyId(),r->sessionId,r->sortie,0);
}
inline bool receiveGarage(CoopGuest& guest,Id sender,Input p){
    using detail::get;
    return detail::check(p,Kind::Garage,40) && !p[5] && !p[6] && !get(p,32) &&
           guest.finish(sender,get(p,8),get(p,16),get(p,24));
}
} // namespace ac6::coopwire
