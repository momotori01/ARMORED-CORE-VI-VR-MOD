#pragma once
#include <cstdint>
// AC6VR.exe --memory-garage: a silent background garage for external memory
// research. The title is confirmed with the synthetic keyboard as in
// --core-garage, but reaching the garage does not close the game. The lock
// holder closes it (live_lock.py close); otherwise one normal shutdown is
// requested after the cap. Pure logic only, shared by the boot module and
// the add-on and covered by tests/memory_hold.cpp.
namespace ac6::hold {
constexpr unsigned defaultMinutes=20,maxMinutes=20;
// AC6VR_HOLD_MINUTES: 1..20 whole minutes. Anything else means 20.
inline unsigned minutes(const wchar_t* text,unsigned length) noexcept {
    if(!text || !length || length>2) return defaultMinutes;
    unsigned value=0;
    for(unsigned i=0;i<length;++i){
        if(text[i]<L'0' || text[i]>L'9') return defaultMinutes;
        value=value*10+unsigned(text[i]-L'0');
    }
    return value>=1 && value<=maxMinutes?value:defaultMinutes;
}
constexpr uint64_t limitMs(unsigned m) noexcept {return uint64_t(m)*60000ull;}
// Replaces the core garage close rule for a hold run: no close on the camera,
// still give up when the title never passed, always stop at the cap.
constexpr bool close(bool attached,uint64_t seen,uint64_t elapsed,uint64_t titleDeadline,unsigned m) noexcept {
    return !attached || (!seen && elapsed>titleDeadline) || elapsed>=limitMs(m);
}
// The game hands a real activation back only during start-up. Later the
// person may have clicked the game window on purpose.
constexpr uint64_t returnWindowMs=150000;
constexpr bool returnFocus(uint64_t elapsed) noexcept {return elapsed<returnWindowMs;}
}
