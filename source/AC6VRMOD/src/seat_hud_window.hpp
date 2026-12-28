#pragma once
#include <cstdint>

namespace ac6::actest {
// Present-local one-shot controller. No camera, input, XR or GPU calls.
// The command stream for the selected frame must be armed one Present earlier.
class SeatHudWindow {
public:
    enum class Action { wait, arm, sample, drain, reject };
    static unsigned parse(const wchar_t* value,unsigned count) noexcept {
        if(!value || count!=4)return 0;
        unsigned ms=0;
        for(unsigned i=0;i<count;++i){
            if(value[i]<L'0' || value[i]>L'9')return 0;
            ms=10*ms+unsigned(value[i]-L'0');
        }
        return ms>=4000 && ms<=8899?ms:0;
    }
    explicit SeatHudWindow(unsigned selected=0):target(selected){}
    unsigned target{};
    bool armed()const noexcept{return phase==Action::arm;}
    Action step(unsigned core,int64_t qpc,uint64_t elapsed,bool qualified,bool seated) noexcept {
        if(!target || phase==Action::reject || phase==Action::drain)return phase;
        if(!qualified || !core || qpc<=0 || elapsed>=9000 || elapsed<lastMs ||
           (previous && (core!=uint64_t(previous)+1 || qpc<=lastQpc)))return phase=Action::reject;
        if(armed()){
            if(!seated || elapsed-lastMs>100)return phase=Action::reject;
            phase=Action::drain;
            return Action::sample;
        }
        previous=core;lastMs=elapsed;lastQpc=qpc;
        if(elapsed<target)return Action::wait;
        if(elapsed-target>100)return phase=Action::reject;
        // Allow a short wait for the first confirmed seat read at 4 s.
        if(!seated)return Action::wait;
        return phase=Action::arm;
    }
private:
    Action phase=Action::wait;
    unsigned previous{};
    int64_t lastQpc{};
    uint64_t lastMs{};
};
} // namespace ac6::actest
