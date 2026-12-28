#pragma once
#include "coop_garage_entrance.hpp"
#include <utility>

namespace ac6 {
// Same-thread opt-in only. The UI, source and binding must outlive finish().
// No cached GaragePass, controller polling, render readback or SDK calls.
class GaragePresent final {
    using Time=std::int64_t;
public:
    struct Observation {
        GarageEntrance::Frame before,after;
        GarageEntrance::Draws draws;
        bool suppressed{},panelClear{};
    };
    struct Source {
        virtual ~Source()=default;
        // Read local evidence captured around the existing UI dispatch.
        // Never synthesize the XR ticket, resource or row during this read.
        virtual bool observed(Observation&) const noexcept=0;
    };
private:
    static inline thread_local GaragePresent* owner{};
    const CoopGarageInvite& ui;
    const Source& source;
    GarageEntrance gate;
    const void* display{};
    Time pending{};
    void clear(){
        display=nullptr;
        pending=0;
        gate.invalidate();
    }
    std::optional<GaragePass> consume(const void* screen,ID3D12Resource* buffer){
        const auto t=std::exchange(pending,0);
        Observation report{};
        if(!t || display!=screen || !buffer || !source.observed(report) ||
           report.before!=report.after || report.after.source!=buffer ||
           report.after.sample.xrTime!=t || report.draws.source!=buffer ||
           report.draws.session!=report.after.sample.session ||
           report.draws.frame!=report.after.sample.frame ||
           report.draws.epoch!=report.after.epoch ||
           GarageEntrance::detect(report.draws)!=report.after.rail){
            clear();return {};
        }
        if(!gate.begin(report.before)) return {};
        return gate.finish(report.after,report.draws,ui,report.suppressed,report.panelClear);
    }
public:
    // Install/destruct on the same owner thread, after the UI and source.
    // A second pilot cannot replace a live binding.
    GaragePresent(const CoopGarageInvite& menu,const Source& evidence):ui(menu),source(evidence){
        if(!owner) owner=this;
    }
    GaragePresent(const GaragePresent&)=delete;
    GaragePresent& operator=(const GaragePresent&)=delete;
    ~GaragePresent(){if(owner==this) owner=nullptr;}
    Time requested() const {return owner==this?pending:0;}
    static void open(const void* screen,Time predicted){
        if(!owner) return;
        if(owner->pending || !screen || screen!=owner->display || predicted<=0) owner->clear();
        if(screen && predicted>0){
            owner->display=screen;
            owner->pending=predicted;
        }
    }
    // Preserve the original Display::finish result, including a flat-only
    // submission. The original caller alone decides whether menu is eligible.
    template<class Display,class Stereo,class Menu>
    static bool finish(Display& screen,const Stereo* pair,const Menu* menu){
        auto finishOnce=[&]{
            if(!owner) return screen.finish(pair,menu);
            auto pass=owner->consume(&screen,!pair && menu?menu->backBuffer:nullptr);
            return screen.finish(pair,menu,pass?&*pass:nullptr);
        };
        const bool sent=finishOnce();
        if constexpr(requires{screen.submittedSeat(pair);})
            screen.submittedSeat(sent?pair:nullptr);
        return sent;
    }
};
} // namespace ac6
