#pragma once
#include <cstdint>

namespace ac6 {
// Feed trusted local simulation samples on the presentation thread. The HUD
// bar fraction, missing HUD and AP==0 cannot establish a down edge. Only the
// squad state controls the radio cutoff. All times use one monotonic ns clock.
class VoiceDamage {
public:
    struct Sample {
        std::int64_t timeNs{};
        std::uint64_t actorId{}; // Local AC instance, not model or account ID.
        int ap{},maxAp{};
        bool acsStaggered{};    // Actual stagger state, not ACS fill.
    };
    struct Effect {bool heavy{},staggered{};};
    // The last hit that started or extended a burst. size is its AP loss as a
    // share of the loss that counts as heavy (Config::lossPercent): >=1 heavy.
    struct Hit {std::int64_t timeNs{};float size{};};
    struct Config {
        // Provisional until recorded mission hits are available for tuning.
        unsigned lossPercent=15;
        std::int64_t burstNs=3'000'000'000;
        std::int64_t freshnessNs=150'000'000;
    };

    VoiceDamage()=default;
    explicit VoiceDamage(Config config):tuning(config){}
    // Reset on pause, sortie change, or loss of the local actor.
    void reset() noexcept {last={};hit=0;size=0;}

    bool submit(Sample s) noexcept {
        if(s.timeNs<=last.timeNs) return false;
        if(!s.actorId || s.maxAp<=0 || s.ap<0 || s.ap>s.maxAp ||
           !tuning.lossPercent || tuning.lossPercent>100 ||
           tuning.burstNs<=0 || tuning.freshnessNs<=0){
            reset();
            last.timeNs=s.timeNs; // A delayed pre-gap packet cannot re-arm.
            return false;
        }
        if(!s.ap || !last.ap || last.actorId!=s.actorId || last.maxAp!=s.maxAp ||
           s.timeNs-last.timeNs>=tuning.freshnessNs){
            hit=0;
        }else{
            // Small hits cannot start a burst on their own. Once noisy,
            // every positive AP loss restarts the full recovery interval.
            // A hit exactly at expiry is already outside the old burst.
            const std::int64_t loss=last.ap-s.ap;
            const bool noisy=(hit && s.timeNs-hit<tuning.burstNs) ||
                             last.acsStaggered || s.acsStaggered;
            if(loss>0 && (noisy || 100*loss>=std::int64_t(s.maxAp)*tuning.lossPercent)){
                hit=s.timeNs;
                size=float(100.*double(loss)/(double(s.maxAp)*tuning.lossPercent));
            }
        }
        last=s;
        return true;
    }
    Effect at(std::int64_t nowNs) const noexcept {
        if(!last.ap || nowNs<last.timeNs || nowNs-last.timeNs>=tuning.freshnessNs) return {};
        return {hit!=0 && nowNs-hit<tuning.burstNs,last.acsStaggered};
    }
    Hit latest() const noexcept {return hit?Hit{hit,size}:Hit{};}
private:
    Config tuning{};
    Sample last{};
    std::int64_t hit{};
    float size{};
};
} // namespace ac6
