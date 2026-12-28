#pragma once
#include "pose_receipt.hpp"

// AC TEST OPERATION. Current Present CPU diagnostics only. Never a BodyFeed,
// pose mailbox, game camera command, ownership decision or prediction.
namespace ac6::movingmount {
struct Window {
    uint64_t frame{},previousFrame{};
    int64_t previous{},present{},consume{},hz{}; // QPC, same Present and thread
    bool operation{};
};
enum class Reject {ok,window,pair,key,selector,clock,stale,axes,geometry,gap};
struct Overlay {
    static constexpr bool ownerKnown=false,hypothesisOnly=true;
    training_mount::Key key;
    receipt::Pair pair;
    int64_t read{},present{},consume{};
    Camera eye;
    Vec pan,neck,head,left,right;
    float gap{};
};
struct Check {
    Reject reason;
    std::optional<Overlay> overlay;
};
inline bool within(int64_t from,int64_t to,int64_t hz,unsigned ms) noexcept {
    return from>0 && to>=from && hz>0 && double(to-from)*1000.<=double(hz)*ms;
}
// Call after captures.finish(currentActor) in recordActors. "current" and
// generationAtDraw come independently from trainingFrame.finish and the
// stock upload. The early copy must also match the finalized draw.
inline Check inspect(const Window& w,const coreactors::Frame& final,bool paired,
                     const corepose::Candidate& current,uint64_t generationAtDraw,
                     const receipt::Sample& early) {
    auto fail=[](Reject why){return Check{why,{}};};
    if(!w.operation || w.frame<=1 || w.frame==UINT64_MAX || w.frame-1!=w.previousFrame ||
       w.hz!=actortiming::frequency() || w.previous>=w.present || w.consume<w.present ||
       !within(w.previous,w.present,w.hz,100))return fail(Reject::window);
    const auto& a=final.rows[0]; const auto& b=final.rows[2];
    if(!paired || final.rejected || !early.finalSeat || !early.stock || !early.finalStock ||
       !a.world || !b.world || !a.checked() || !b.checked() ||
       !a.checked()->state || !b.checked()->state || final.rows[1].main || final.rows[1].other ||
       final.rows[1].gbuffer || final.rows[3].gbuffer)return fail(Reject::pair);
    const auto keys=receipt::identify(final);
    if(current.frame!=w.frame || current.model!=8070 || !generationAtDraw ||
       generationAtDraw!=a.generation || early.generation!=generationAtDraw ||
       !receipt::identical(early.seat,current) || !keys.player.serial || !keys.trainer.serial ||
       early.pair!=keys || a.generation==b.generation || a.ticket==b.ticket)
        return fail(Reject::key);
    if(!keys.player.sameRefs)return fail(Reject::selector);
    auto ordered=[&](const coreactors::Entry& e){
        const auto& t=e.timing;
        return w.previous<t.b4Bind && w.previous<t.b5Bind &&
            t.b4Bind<=t.b4Begin && t.b5Bind<=t.b4Begin && t.b4Begin<=t.b4End &&
            t.b4End<=t.b5Begin && t.b5Begin<=t.b5End && t.b5End<=e.submission.qpc &&
            e.submission.qpc<=early.pairReady;
    };
    if(!ordered(a) || !ordered(b) || !early.seatSerial ||
       early.seatSerial>early.pairSerial || early.pairSerial<std::max(keys.player.serial,keys.trainer.serial) ||
       !(w.previous<early.begin && early.begin<=early.seatReady && early.seatReady<=early.pairReady &&
         early.pairReady<=early.mountReady && early.mountReady<w.present))return fail(Reject::clock);
    // Limit age from the earlier player read. Trainer is only a pairing witness.
    if(!within(a.timing.b4End,w.consume,w.hz,8))return fail(Reject::stale);
    const auto base=training_mount::basis(*a.world);
    auto same=[&](Vec p,Vec q){return trainingview::closeTo(p,q,.0001f);};
    auto bindOK=[&](Vec p,Vec q){return same(training_mount::point(base,p),q);};
    if(!current.spine.usable() || !same(base.right,current.spine.right) ||
       !same(base.up,current.spine.up) || !same(base.forward,current.spine.forward) ||
       !bindOK(current.bind.spine,current.spine.position) ||
       !bindOK(current.bind.neck,current.neck) || !bindOK(current.bind.head,current.head) ||
       !bindOK(current.bind.left,current.left) || !bindOK(current.bind.right,current.right))
        return fail(Reject::axes);
    auto root=current.spine;root.position=current.eye;
    if(!trainingview::groundSeat(root))return fail(Reject::geometry);
    const auto v=trainingview::checkedMount(final,current,generationAtDraw,paired);
    if(v.evidence!=trainingview::Evidence::same || !v.measured ||
       v.key!=training_mount::Key{w.frame,generationAtDraw,a.ticket,8070} ||
       v.otherGeneration!=b.generation || v.otherTicket!=b.ticket)
        return fail(Reject::geometry);
    const auto& m=*v.measured;
    if(!m.eye.usable() || !same(m.b4Eye,current.eye) || !finite(m.pan) ||
       !finite(m.neck) || !finite(m.head) || !finite(m.left) || !finite(m.right))
        return fail(Reject::geometry);
    if(!(m.independentGap>=0 && m.independentGap<.005f))return fail(Reject::gap);
    return {Reject::ok,Overlay{v.key,keys,a.timing.b5End,w.present,w.consume,m.eye,
                                m.pan,m.neck,m.head,m.left,m.right,m.independentGap}};
}
// Call synchronously on the Present thread with this Present's own stamps.
// No result is retained or delivered on failure. The sink must draw only
// within the callback, without queueing an overlay for a later Present.
template<class Sink>
inline Reject renderNow(Window w,const coreactors::Frame& final,bool paired,
                        const corepose::Candidate& current,uint64_t generationAtDraw,
                        const receipt::Sample& early,Sink&& sink) {
    w.consume=actortiming::now();
    auto check=inspect(w,final,paired,current,generationAtDraw,early);
    if(!check.overlay)return check.reason;
    const auto at=actortiming::now();
    if(at<w.consume || !within(final.rows[0].timing.b4End,at,w.hz,8))return Reject::stale;
    check.overlay->consume=at;
    sink(static_cast<const Overlay&>(*check.overlay));
    return Reject::ok;
}
} // namespace ac6::movingmount
