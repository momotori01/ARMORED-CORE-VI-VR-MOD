#pragma once
// ARM TRACE outside co-op: the same Exchange, staged by the add-on itself.
// The roster's place is taken by the controlled AC and a number for its sortie.
//
// Present thread only, once per frame, around Exchange::request:
//   finish() -> solo.order() to the game thread -> solo.prepare() -> request(t) -> solo.stage(t,...)
#include "arm_trace_exchange.hpp"
#include "ac6_arms.hpp"

namespace ac6::armtrace {
class Solo {
    Exchange& channel;
    Exchange::Lease lease{};
    std::uintptr_t player{};
    CoopLobby::Id sortie{};
    bool controlled{};
public:
    // What the game shows now. weaponsKnown: the game asks for its four weapons
    // at the slot that weapon_hold.hpp answers. Without that proof an arm must
    // not be traced, the switch would not stop the weapons.
    struct Game {std::uintptr_t player{};bool control{},weaponsKnown{};};
    explicit Solo(Exchange& c=armExchange()):channel(c){}
    Solo(const Solo&)=delete;
    Solo& operator=(const Solo&)=delete;
    ~Solo(){channel.retire(lease);}

    // The pose for the AC's own arms. Also while a co-op sortie owns the channel.
    arms::Order order(std::int64_t now){
        const auto local=channel.local();
        arms::Order out{};
        out.stamp=now;
        for(unsigned i=0;i<2;++i){
            if(!(local.pose.driven&(1u<<i)) || !local.binding[i]) continue;
            out.generation=local.binding[i]/2;
            out.driven|=1u<<i;
            out.arm[i]=local.pose.arm[i];
        }
        return out;
    }
    // A co-op endpoint claims the channel at any time. Take it back when idle.
    void prepare(){if(!channel.owns(lease)) lease=channel.claimIdle();}
    bool stage(Time t,const Game& game,const arms::Seen& seen){
        const bool now=game.player && game.control;
        if(now && (!controlled || game.player!=player)) ++sortie;
        controlled=now;
        player=game.player;
        if(!lease || t<=0) return false;
        // The last pose seen stays good through a pause: only its AC must match.
        const bool known=now && seen.player==game.player && game.weaponsKnown;
        return channel.stage(lease,t,Session::captureSolo(game.player,sortie,t,known,seen.rigs()));
    }
};
} // namespace ac6::armtrace
