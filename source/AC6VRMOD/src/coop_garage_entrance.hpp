#pragma once
#include "coop_garage_layer.hpp"
#include <array>
#include <cmath>
#include <optional>

namespace ac6 {
// Idle by default. Selection/Ready require independent suppression evidence.
// This consumer never grants ownership or changes selection.
// Keep on the display thread and use the borrowed pass immediately in finish().
class GarageEntrance {
public:
    using Id=std::uint64_t;
    using Row=CoopGarageRow::Native;
    struct Anchor {
        double x{},y{},sx{},sy{};
        unsigned indices{};
    };
    // Prevalidated unique guide, stencil mask, clip, fill, text, help in one
    // native UI chain. See garage_vertex_review.targets for the batch shapes.
    struct Draws {
        Id session{},frame{},epoch{};
        ID3D12Resource* source{};
        std::array<Anchor,6> points{};
        bool unique{};
    };
    struct Frame {
        CoopGarageRow::Sample sample{};
        // Increase epoch on focus, menu, ownership or layout transitions,
        // including a loss and regain between adjacent observations.
        Id epoch{},sequence{};
        ID3D12Resource* source{};
        Row rail{};
        bool root{},layout{},transition{};
        bool operator==(const Frame&) const=default;
    };
    static Row detect(const Draws& draws){
        if(!draws.unique)return Row::Unknown;
        auto within=[](double x,double y,double d){return std::abs(x-y)<=d;};
        const auto& [guide,mask,clip,fill,text,help]=draws.points;
        const bool design=text.indices==48 && help.indices==366;
        const bool operation=text.indices==54 && help.indices==432;
        if(!design && !operation)return Row::Unknown;
        const double y=design?157.:536.8;
        auto match=[&](const Anchor& a,unsigned count,double x,double top,double sx,double sy){
            return a.indices==count && within(a.x,x,.5) && within(a.y,top,.5) &&
                   within(a.sx,sx,sx*.001) && within(a.sy,sy,sy*.001);
        };
        if(!match(guide,30,91,y,.0000450189291,.000747008773) ||
           !match(mask,6,98,y-38.55,422,78.05) ||
           !match(clip,6,312,y+.475,.00610426115,.00094692345) ||
           !match(fill,30,277.5,y+.5,.00524890143,.000945397245) ||
           !match(text,design?48:54,153,y-14,.05,.05) ||
           !match(help,design?366:432,92,750,.05,.05) ||
           !within(mask.y+mask.sy/2,clip.y,.1) || !within(clip.y,fill.y,.1))
            return Row::Unknown;
        return design?Row::Design:Row::Operation;
    }
    // Call on every observation, including unknown or non-garage frames.
    // sequence counts successive observations, never a recycled buffer index.
    bool begin(const Frame& f){
        if(pending) invalidate();
        const auto& s=f.sample;
        if(!s.session || !s.frame || !f.epoch || !f.sequence || s.xrTime<=0 ||
           s.session<session || (s.session==session &&
           (s.frame<=frame || f.sequence<=sequence || s.xrTime<=time || f.epoch<epoch))){
            invalidate();
            return false;
        }
        const bool paired=prior && s.session==session && f.epoch==epoch &&
                          f.sequence==sequence+1 && s.row==row;
        session=s.session;frame=s.frame;sequence=f.sequence;time=s.xrTime;epoch=f.epoch;
        if(!f.root || !f.layout || f.transition || !f.source || !s.slotClear ||
           !s.modEnabled || !s.foreground || !s.exclusive || s.row!=f.rail ||
           (s.row!=Row::Design && s.row!=Row::Operation)){
            invalidate();
            return false;
        }
        prior=true;row=s.row;
        if(!paired || !s.verifiedRootPair)return false;
        pending=f;
        return true;
    }
    // Draws identify the original row before any proven native suppression.
    std::optional<GaragePass> finish(const Frame& now,const Draws& d,const CoopGarageInvite& owner,
                                     bool suppressed=false,bool panelClear=false){
        const auto& s=now.sample;
        if(!pending || *pending!=now || d.epoch!=now.epoch || d.session!=s.session ||
           d.frame!=s.frame || d.source!=now.source || detect(d)!=s.row ||
           !owner.garageInk(s,s.xrTime,suppressed,panelClear)){
            invalidate();
            return {};
        }
        pending.reset();
        return GaragePass{owner,s,now.source,suppressed,panelClear};
    }
    void invalidate(){pending.reset();prior=false;row=Row::Unknown;}
private:
    Id session{},frame{},epoch{},sequence{};
    std::int64_t time{};
    Row row{};
    bool prior{};
    std::optional<Frame> pending;
};
} // namespace ac6
