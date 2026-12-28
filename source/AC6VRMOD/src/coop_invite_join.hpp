#pragma once
#include "coop_invite.hpp"

namespace ac6::coopjoin {
// Separate, fixed-size admission messages before Ready/Launch. A peer ID
// here is a claim, never a substitute for the transport's actual sender.
using Packet=std::array<std::uint8_t,40>;
using Input=std::span<const std::uint8_t>;
using Id=CoopInvite::Id;
namespace detail {
inline Packet encode(std::uint8_t kind,const CoopInvite::Join& j){
    Packet p{'A','C','6','J',1,kind,0,0};
    unsigned offset=8;
    for(Id id:{j.room,j.host,j.guest,j.attempt})
        for(unsigned k=0;k<8;++k) p[offset++]=std::uint8_t(id>>(8*k));
    return p;
}
inline std::optional<CoopInvite::Join> decode(Input p,std::uint8_t kind){
    if(p.size()!=Packet{}.size() || p[0]!='A' || p[1]!='C' || p[2]!='6' || p[3]!='J' ||
       p[4]!=1 || p[5]!=kind || p[6] || p[7]) return {};
    CoopInvite::Join j{};
    unsigned offset=8;
    for(Id* id:{&j.room,&j.host,&j.guest,&j.attempt}){
        for(unsigned k=0;k<8;++k) *id|=Id(p[offset++])<<(8*k);
        if(!*id) return {};
    }
    if(j.host==j.guest) return {};
    return j;
}
}
inline Packet request(const CoopInvite::PendingJoin& pending){return detail::encode(1,pending.request);}
inline Packet grant(const CoopInvite::Grant& reply){return detail::encode(2,reply.request);}
template<class Send>
bool approve(CoopInvite& host,CoopInvite::Entry entry,Id sender,Id currentAttempt,Input p,Send send){
    auto j=detail::decode(p,1);
    return j && host.approve(entry,sender,currentAttempt,*j,[&](Id target,const CoopInvite::Grant& reply){
        return send(target,grant(reply));
    });
}
inline bool joined(CoopInvite& guest,CoopInvite::Entry entry,Id sender,
                   const CoopInvite::PendingJoin& pending,Input p){
    auto j=detail::decode(p,2);
    return j && guest.joined(entry,sender,pending,{*j});
}
} // namespace ac6::coopjoin
