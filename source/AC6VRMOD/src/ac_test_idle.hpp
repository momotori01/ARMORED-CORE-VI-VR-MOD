#pragma once
#include <cstdint>

namespace ac6::actest {
// Use the earlier sampled frame/poll clock: a stamp from after that sample
// must not look like weeks of inactivity after a 32-bit subtraction. A real
// small interval across rollover remains valid. No timestamps are logged.
[[nodiscard]] constexpr const char* idleDenial(uint32_t sampled,uint32_t stamp,uint32_t previous){
    if(!stamp)return "idle-unavailable";
    const uint32_t age=sampled-stamp;
    if(age>=0x80000000u)return "idle-clock";
    if(age<2000u)return "recent-input";
    if(previous && previous!=stamp)return "input-changed";
    return nullptr;
}
} // namespace ac6::actest
