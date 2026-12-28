#pragma once
#include <chrono>
#include <cmath>
#include <cstdint>

namespace ac6::actest {
// Only the optional half-second mesh survey. Never reschedule a camera,
// actor, HUD or input sample, and never discard a survey already captured.
inline constexpr std::chrono::milliseconds surveyPeriod{500};

// Native diagnostic only. The two existing waits follow the accepted HUD
// and a passive CAPTURE respectively. Neither wait opens a new UI step.
inline unsigned soloWait(bool settling,unsigned step,unsigned first,unsigned image,
                         uint64_t now,uint64_t until) noexcept {
    if(!settling || step!=1 || !first || image<first || image-first>1 ||
       now>=until || until-now<220 || until-now>1050)return 0;
    return 1+image-first;
}

// A scheduling hint only. The offline rigid, selector, generation and
// ownership checks remain authoritative. Do not publish or reuse this pose.
struct SoloSurvey {
    using Point=std::chrono::steady_clock::time_point;
    unsigned garage{},matched{},stable{},last{},used{};
    float reference{};
    void record(unsigned sample,uint64_t ticket,float height,bool same) noexcept {
        if(!sample || sample<=last || !std::isfinite(height))return;
        if(sample!=last+1 || ticket!=2)stable=0;
        if(ticket==1 && same){
            if(!garage)reference=height;
            if(std::abs(height-reference)<.01f && std::abs(reference-2.172f)<.01f)++garage;
        }else if(ticket==2 && garage>=2){
            if(std::abs(height-reference)<.05f){
                ++stable;
                if(same)++matched;
            }else stable=0;
        }
        last=sample;
    }
    bool offer(unsigned wait,unsigned sample,Point now,Point due) noexcept {
        using namespace std::chrono;
        if(!wait || wait>2 || wait<=used || stable<2 || matched>=2 ||
           sample!=last || due-now<milliseconds(200) ||
           due-now>milliseconds(270))return false;
        used=wait;
        return true;
    }
};
inline bool deferLateSurvey(bool movingTrial,bool sampled,
                            std::chrono::steady_clock::time_point finished,
                            std::chrono::steady_clock::time_point& due) noexcept {
    if(!movingTrial || !sampled || finished<due)return false;
    due=finished+surveyPeriod;
    return true;
}
}
