#pragma once
#include "controls.hpp"

namespace ac6 {
// Seat ejection handle: the yellow and black ring on the front edge of the
// stock CAB03 seat. Grip it like a lever (Index force 10% on / 5% off, squeeze
// travel 75% / 45%) and pull it up to request the system menu once.
//
// The ring travels with the seat, and so does the head: a hand relative to the
// recentred origin is already relative to the seat. Pass Pair::panel, not
// Pair::anchor(), and the ring needs no knowledge of the seat shift.
struct EjectHandle {
    // Seat metres. Middle of the opening of the ring (y .225 to .330), where the model has it.
    static constexpr Vec grip{0,.300f,.197f};
    static constexpr Vec pull{0,1,0};
    // Capture sphere around the grip and the release distance from the
    // stroke line. The body hides most of the ring, so the sphere is wide
    // enough to find by feel, with a tick of the controller on the way in and
    // another on the grab. A palm resting on a thigh, a knee or in the lap
    // stays .13 m or more from the grip, the seat lever and the sticks .27 m.
    // The pull has to go up: beyond 60 mm to any side the handle is let go.
    static constexpr float capture=.10f,lateral=.06f;
    // A hand leaves this far before the next tick: none at a trembling edge.
    static constexpr float rearm=.13f;
    // The handle follows the hand for 55 mm. The menu opens at full stroke.
    static constexpr float stroke=.055f;
    float travel{};          // rendered pull, 0..1
    bool hover{};            // a free hand is inside the capture sphere
    int owner=-1;            // hand holding the handle
    int pulse=-1;            // hand that completed a pull this update, else -1
    int entered=-1;          // hand that came within reach this update, else -1
    int grabbed=-1;          // hand that took the handle this update, else -1
    void reset(){*this=EjectHandle{};}
    // Once per stereo pair, before the lever latch and after GlovePose::update.
    // `enabled` is false during startup, shutdown, pause or a lost seat.
    // `busy` marks a hand latched on a lever: it can never take the handle.
    // It is taken where it is seen; how far it is pulled is the hand's own way.
    void update(const HandInput (&hands)[2],const Stands& panel,float dt,bool enabled,
                const bool (&busy)[2]){
        pulse=entered=grabbed=-1;
        hover=false;
        if(!enabled || !(dt>0 && dt<=.2f)){release();return;}
        for(int i=0;i<2;++i){
            const auto& h=hands[i];
            auto& s=side[i];
            if(!h.tracked || !finite(h.position) || !std::isfinite(h.pressure) ||
               h.pressure<0 || h.pressure>1){
                drop(i);
                continue;
            }
            if(s.force.has_value() && *s.force!=h.force){
                drop(i);
            }
            s.force=h.force;
            const float on=h.force?.10f:.75f,off=h.force?.05f:.45f;
            if(h.pressure<=off) s.blocked=false;
            const bool pressed=!s.blocked && (s.down?h.pressure>off:h.pressure>=on);
            const Vec p=h.inSeat(panel.level);
            if(!finite(p)){drop(i);continue;}
            const Vec gap=minus(h.inSeat(panel.seen),grip);
            const float away=dot(gap,gap);
            const bool inside=away<capture*capture;
            if(inside && !busy[i] && owner<0){
                hover=true;
                if(!s.close) entered=i;
                s.close=true;
            }
            if(away>rearm*rearm) s.close=false;
            if(pressed && !s.down && owner<0 && inside && !busy[i]){
                owner=grabbed=i;
                s.start=p;
                s.fired=false;
            }
            s.down=pressed;
            if(owner!=i) continue;
            const Vec d=minus(p,s.start);
            const float along=dot(d,pull);
            const Vec off_axis=minus(d,scale(pull,along));
            if(!pressed || busy[i] || dot(off_axis,off_axis)>lateral*lateral || along< -.06f){
                owner=-1;
                travel=0;
                continue;
            }
            travel=std::clamp(along/stroke,0.f,1.f);
            if(travel>=1 && !s.fired){
                s.fired=true;
                pulse=i;
            }
        }
    }
    // Rendered displacement of the handle in seat metres.
    Vec offset() const {return scale(pull,travel*stroke);}
    // Drop the grip. A hand still squeezing must open before it grabs again.
    void cancel(){release();pulse=entered=grabbed=-1;}
private:
    struct Side {
        bool down{},blocked{},fired{};
        bool close{};       // within reach and not yet well away again
        Vec start{};
        std::optional<bool> force;
    } side[2];
    // Lost, invalid or changed input. A hand often vanishes for a moment
    // between the legs: that alone must not tick again.
    void drop(int i){
        if(owner==i){owner=-1;travel=0;}
        const bool close=side[i].close;
        side[i]={};
        side[i].close=close;
        side[i].blocked=true;
    }
    void release(){
        owner=-1;
        travel=0;
        for(auto& s:side){
            // A grip held through a disabled frame must be released first, also one that has closed meanwhile. An open hand is
            // free again with the next update.
            s.blocked=true;
            s.down=false;
            s.fired=false;
        }
    }
};
} // namespace ac6
