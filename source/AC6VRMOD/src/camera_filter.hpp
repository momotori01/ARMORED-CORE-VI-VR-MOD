#pragma once
#include "stereo.hpp"

namespace ac6 {
// The camera the game is about to draw with is the one that was written for the eye. Measured as a difference:
// a product of two directions also fails when both are the same but a little shorter than 1, and the picture
// of that frame was thrown away (runs of up to 52 black frames, docs/frame_pacing.md).
[[nodiscard]] inline bool sameView(const Camera& read,const Camera& written) noexcept {
    const auto apart=[](Vec a,Vec b){const Vec d=minus(a,b);return dot(d,d);};
    // 0.1 mm and a quarter of a degree. Written so that a value that is no number fails.
    return apart(read.position,written.position)<=1e-8f && apart(read.forward,written.forward)<=2e-5f &&
           apart(read.up,written.up)<=2e-5f;
}

// Keep one instance per vehicle camera. Feed the original game pose once per
// sample, before Seat::locate. Never feed back the pose written for an eye.
class CameraFilter {
    Camera previous{};
    Vec velocity{}, correction{}; // world units/s and world units
    XrTime lastTime{};
    float lastScale{};
    float interval{}; // estimated display interval, seconds
    static constexpr float kFull=.01f,kGone=.03f; // metres of error: corrected in full up to the first, not at all from the second
public:
    void reset() { *this=CameraFilter{}; }

    Camera apply(XrTime time,Camera base,bool enabled=false,float unitsPerMetre=1.f) {
        if(!enabled || !base.usable() || !std::isfinite(unitsPerMetre) || unitsPerMetre<=0) {
            reset();
            return base;
        }
        auto restart=[&] {
            previous=base;
            lastTime=time;
            lastScale=unitsPerMetre;
            interval=0;
            correction=velocity={};
            return base;
        };
        if(lastScale!=unitsPerMetre || time<lastTime) return restart();
        Vec step=minus(base.position,previous.position);
        // Squared Frobenius distance of the bases = 8 sin²(angle/2).
        // Include roll, even when the forward vector is stationary.
        auto lengthSq=[](Vec v){return dot(v,v);};
        float turn=lengthSq(minus(base.right,previous.right))+
                   lengthSq(minus(base.up,previous.up))+
                   lengthSq(minus(base.forward,previous.forward));
        if(time==lastTime) {
            if(turn!=0 || lengthSq(step)!=0) return restart();
            base.position=plus(base.position,correction);
            return base;
        }
        float dt=float(std::uint64_t(time)-std::uint64_t(lastTime))*1e-9f;
        // A lost XR sample can skip the call entirely. The absolute timeout
        // alone misses a one-frame gap, leaving stale velocity after recovery.
        // Ignore repeated timestamps above, and tolerate normal timing jitter.
        // If both the position and orientation are held through a cadence
        // change, stale prediction would move a stopped camera on its own.
        bool held=lengthSq(step)==0 && turn==0;
        bool rateJump=interval>0 && (dt>1.25f*interval || dt<.8f*interval);
        if(dt<.001f || dt>.1f || (interval>0 && dt>=1.75f*interval) || (held && rateJump) ||
           turn>.1363f || turn>79.f*dt*dt ||
           !finite(step) || std::sqrt(lengthSq(step))>5.f*unitsPerMetre)
            return restart(); // gap, >15 degrees, ~360 degrees/s or teleport
        // Adopt a faster cadence on its first good interval. Otherwise a
        // dropped sample during recovery from 30 to 90 FPS can look shorter
        // than the old average for several frames. Average small jitter.
        interval=interval>0 && dt>=.85f*interval ? interval+.125f*(dt-interval) : dt;

        // Constant-velocity prediction follows a steady boost without dragging
        // the camera. Smooth only small prediction errors (alpha-beta filter).
        Vec predicted=plus(correction,scale(velocity,dt));
        Vec error=minus(step,predicted);
        const float off=std::sqrt(lengthSq(error))/unitsPerMetre;
        if(!finite(error) || off>=kGone) {
            // Keep cadence across a change of speed, but drop the offset.
            previous=base;
            lastTime=time;
            correction={};
            velocity=scale(step,1.f/dt);
            return base;
        }
        // A large error is a movement, a small one a shake. The correction fades between the two: dropped at once it was a
        // hop, and a shake of 1 cm grew by it (docs/body_camera.md).
        const float share=off>kFull ? (kGone-off)/(kGone-kFull)*kFull/off : 1.f;
        float decay=std::exp(-dt/.085f);
        correction=scale(error,-decay*decay*share);
        velocity=plus(velocity,scale(error,(1-decay)*(1-decay)/dt));
        previous=base;
        lastTime=time;
        base.position=plus(base.position,correction);
        return base;
    }
};
} // namespace ac6
