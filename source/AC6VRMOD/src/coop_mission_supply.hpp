#pragma once
#include "coop_messages.hpp"
#include "coop_mission.hpp"

namespace ac6::coopwire {
struct SupplyPair { Packet notice,status; };

// The ordinary recovery path must not turn either half into an initial
// snapshot. The adapter retains the complete pair for ordered redelivery.
inline std::optional<SupplyPair> resupply(const CoopLobby& host,const CoopMission& mission){
    auto e=mission.supplyNotice(host);
    auto state=recovery(host);
    if(!e || !state) return {};
    const auto& a=e->attempt;
    auto p=detail::make(Kind::Resupply,a.lobby,a.session,a.sortie,e->after.tick);
    p[5]=std::uint8_t(e->roster.count);
    detail::put(p,40,a.mission);
    detail::put(p,48,a.number);
    detail::put(p,56,e->before.tick);
    for(unsigned i=0;i<4;++i){
        p[64+2*i]=std::uint8_t(e->before.kits[i]);
        p[65+2*i]=std::uint8_t(e->before.kits[i]>>8);
        p[72+2*i]=std::uint8_t(e->after.kits[i]);
        p[73+2*i]=std::uint8_t(e->after.kits[i]>>8);
    }
    (*state)[4]=std::uint8_t(Kind::SupplyStatus);
    return SupplyPair{p,*state};
}

// Expected attempt is locally confirmed. Authenticate both senders separately
// via transport. Never infer either sender or the attempt from the payload.
inline bool receiveResupply(CoopGuest& guest,const CoopMission::Attempt& expected,
                            Id fromNotice,Input p,Id fromStatus,Input state){
    using detail::get;
    auto before=guest.status();
    auto after=readRecovery(guest,state,Kind::SupplyStatus);
    if(!before || !after || !expected.number || !expected.mission || fromNotice!=fromStatus ||
       !detail::check(p,Kind::Resupply,80) || p[6] || p[5]!=state[5] ||
       get(p,8)!=expected.lobby || get(p,16)!=expected.session ||
       get(p,24)!=expected.sortie || get(p,40)!=expected.mission ||
       get(p,48)!=expected.number || get(p,56)!=before->tick) return false;
    for(unsigned offset=8;offset<=32;offset+=8)
        if(get(p,offset)!=get(state,offset)) return false;
    for(unsigned i=0;i<4;++i){
        auto kits=[&](unsigned base){
            return unsigned(p[base+2*i])+(unsigned(p[base+2*i+1])<<8);
        };
        if(kits(64)!=before->kits[i] || kits(72)!=after->kits[i]) return false;
    }
    return guest.applyResupply(fromNotice,expected.lobby,expected.session,expected.sortie,*before,*after);
}
} // namespace ac6::coopwire
