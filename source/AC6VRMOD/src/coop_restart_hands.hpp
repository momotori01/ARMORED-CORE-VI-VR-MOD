#pragma once
#include "ignition.hpp"
#include <optional>

namespace ac6 {
// Present -> local simulation only. No grip, click, trigger axis, pad,
// voice panel state, joint overrides or network representation.
struct RestartHands {
    using Id=std::uint64_t;
    std::int64_t when{};
    Id lobby{},session{},sortie{},pilot{},lease{},shutdown{},actor{};
    struct Hand {Camera basis;float index;bool unseen{};};   // unseen: a controller that is off or out of sight; the other one is enough
    Hand hands[2]{};
    bool switches{};                 // all eight were up in the cabin of this pair

    // During a shutdown retain the separate manual COM switch, but
    // release its contact if a restart stroke could own either finger.
    static bool voiceClear(const GlovePose (&poses)[2]){
        for(int i=0;i<2;++i){
            const auto& g=poses[i];
            if(!g.visible) continue;            // not there: touches nothing
            if(!g.basis.usable() || !(g.index>=0 && g.index<=1)) return false;
            auto tip=Ignition::fingertip(g,i);
            for(int k=0;k<Ignition::Count;++k){
                auto delta=minus(tip,Ignition::buttons[k]);
                auto z=dot(delta,Ignition::push[k]);
                auto lateral=minus(delta,scale(Ignition::push[k],z));
                if(z>-.045f && z<=.055f && dot(lateral,lateral)<.023f*.023f) return false;
            }
        }
        return true;
    }
    // Convert the unmodified pair once, in the exact rendered seat frame.
    static std::optional<RestartHands> capture(RestartHands key,const XrPosef& anchor,
                                               const HandInput (&input)[2]){
        const auto& q=anchor.orientation;
        if(!key.lobby || !key.session || !key.sortie || !key.pilot || !key.lease ||
           !key.shutdown || key.when<=0 || !finite(anchor.position) ||
           !(std::abs(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w-1)<.001f)) return {};
        for(unsigned i=0;i<2;++i){
            const auto& h=input[i];
            key.hands[i]={{},0,true};
            if(!h.tracked || !h.oriented) continue;
            if(!(h.trigger>=0 && h.trigger<=1)) return {};
            GlovePose raw;
            raw.update(h,anchor);
            if(!raw.visible || !raw.basis.usable()) continue;
            key.hands[i]={raw.basis,raw.index};
        }
        if(key.hands[0].unseen && key.hands[1].unseen) return {};
        return key;
    }
};
} // namespace ac6
