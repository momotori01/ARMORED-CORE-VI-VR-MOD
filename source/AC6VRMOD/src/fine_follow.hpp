#pragma once
// The world is drawn as finely as the graphics card has time for.
//
// With a game picture of 3200 x 1800 the edges of far things have steps a quarter smaller than with 2560 x 1440, and it costs about
// 1.3 ms more for each eye. In a quiet place there is time for that, in a fight there is not: then pictures are left out, which is worse
// than coarser edges. narrow_view.hpp can draw the world into any part of the buffers, and that part can be another one in every picture.
// So the part follows the time: never fewer points than 2560 x 1440 has, never more than there are.
//
// The measure is the second eye's replay on the graphics card. It is the game's drawing and nothing else, it does not hold the waiting for
// the display as the first eye's time does, and it does not depend on how many pictures reach the headset. The user's session of 2026-12-25
// (75 Hz): 75 pictures a second up to 4.3 ms of it, 60 to 73 at 4.9, 47 at 5.4. A third of the display's period is where it begins to fail.
//
// AC6VR_FINE_FOLLOW=1 on, t: another fineness every second, to look at the change itself; else every point is drawn as before. A recorded check
// (AC6VR_HMD_RECORD=1) begins with every point, and the End key goes round them. A fixed AC6VR_FINENESS goes before it.
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace ac6::fine {
inline constexpr int kChoices=3;                    // of the key: 0 follow, 1 as few points as allowed, 2 all of them
inline constexpr int kTry=3;
// What the program was started with; -1: nothing, and nothing is touched.
[[nodiscard]] inline int asked() {
    static const int value=[]{
        wchar_t v[3]{};
        if(GetEnvironmentVariableW(L"AC6VR_FINE_FOLLOW",v,3)==1 && (v[0]==L'1' || v[0]==L't')) return v[0]==L't'?kTry:0;
        return GetEnvironmentVariableW(L"AC6VR_HMD_RECORD",v,3)==1 && v[0]==L'1'?2:-1;
    }();
    return value;
}
[[nodiscard]] inline bool follows() { return asked()>=0; }
inline constexpr int kStep=5;                       // hundredths of the points in a row
inline constexpr float kHeavy=.335f,kLight=.30f;    // of the display's period
inline constexpr uint64_t kWindow=500;              // ms over which the replays are averaged
inline constexpr int kCalm=4,kCalmMost=40;          // windows that have to be light before a step up

// The hundredths that leave the width of 2560. 100: the picture is not larger than that.
[[nodiscard]] constexpr int floor(uint32_t width) noexcept { return width<=2560?100:std::max(50,int((2560*100+width-1)/width)); }

// Written by the presenting thread, taken by the camera's.
class Replays {
    std::atomic<uint64_t> sum{};     // how many in the upper 24 bits, microseconds in the lower 40
public:
    void add(uint32_t microseconds) noexcept { sum.fetch_add((1ull<<40)+microseconds,std::memory_order_relaxed); }
    // The mean in ms since the last call; 0 when there was none.
    [[nodiscard]] float take() noexcept {
        const auto v=sum.exchange(0,std::memory_order_relaxed);
        return v>>40?float(double(v&((1ull<<40)-1))/double(v>>40)*1e-3):0.f;
    }
};
inline Replays replays;

inline std::atomic<int64_t> period{};               // ns: the shortest the runtime has named. It names a longer one while it halves the rate.
inline void display(int64_t ns) noexcept {
    if(ns<4'000'000 || ns>40'000'000) return;
    const auto was=period.load(std::memory_order_relaxed);
    if(!was || ns<was) period.store(ns,std::memory_order_relaxed);
}
inline std::atomic<int> choice{std::max(0,asked())};

class Follow {
    int value{},calm{},wait{kCalm};
    uint64_t next{},raised{},quiet{};
    float mean{};
public:
    [[nodiscard]] float last() const noexcept { return mean; }
    template<class Source> [[nodiscard]] int now(uint64_t ms,Source& source,int64_t display,int least,int chosen) noexcept {
        if(!value || value<least) value=least;      // begins with the fewest: a mission's first seconds are the heaviest
        if(chosen){ next=0; return chosen==1?least:chosen==2?100:std::min(100,least+kStep*int(ms/1000%5)); }
        if(!next){ next=ms+kWindow; (void)source.take(); calm=0; return value; }
        if(ms<next) return value;
        next=ms+kWindow;
        mean=source.take();
        if(!(mean>0) || display<=0){ calm=0; return value; }          // no second eye: a menu, a film
        const float limit=float(double(display)*1e-6);
        if(mean>kHeavy*limit){
            calm=0;
            if(value>least){
                if(raised && ms-raised<10000) wait=std::min(wait*2,kCalmMost);     // that step up was one too many: later next time
                value=std::max(least,value-kStep*(mean>1.15f*kHeavy*limit?2:1));
                raised=0;
            }
            quiet=ms;
            return value;
        }
        if(wait>kCalm && ms-quiet>60000){ wait=kCalm; quiet=ms; }
        const int up=std::min(100,value+kStep);
        // More points make only a part of the work longer: between the first and the second power of the number in a row.
        const float then=mean*std::pow(float(up)/float(value),1.4f);
        if(up==value || then>kLight*limit){ calm=0; return value; }
        if(++calm<wait) return value;
        calm=0;
        raised=ms;
        return value=up;
    }
};
} // namespace ac6::fine
