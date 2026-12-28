#pragma once
// The game's own temporal antialiasing (TempAA) with numbers that suit a picture seen through lenses.
//
// As it comes it shifts the picture to 2 places in turn, a third of a pixel apart, and drops the frame before as soon as a point's
// movement differs from it by a tenth of a pixel, which a head does all the time. In the headset nothing of it can be seen (2026-12-25, 174).
//
// AC6 1.09. The object is view+BB30. The names are the game's own, from its list of things to try (0x1423E6AC0):
//   +8 IgnoreParamFromOutside  +9 Enable  +C AA MODE (4: TempAA)  +5C FeedbackWeight  +60 VelocityWeightFactor  +64 JitterCount
//   +6C SharpenIntensity  +124 the place now
// 0x1423EA670 copies them for every picture from the table of the map (all but +60), unless +8 is set. 0x1423E89B0 makes the shift out
// of +124 (Halton 2 and 3), 0x1423E85DE counts it on, up to +64. So +8 is set here, and left out for one picture now and then: what the
// map asks for still arrives. That picture has the table's sharpening, a little softer than ours. So it comes every two seconds only for
// ten seconds after the cockpit has come or gone (another place, another table), and then once a minute.
//
// Only while AC6VR itself has switched the smoothing on (game_quality.hpp): without a headset the game keeps its own.
// AC6VR_TAA=8,0.1,0.5,0.95 places, slack, sharpening, how much of the frame before is kept. What is left out is as usual here. 0: the game's own numbers.
#include "game_quality.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string_view>
#include <utility>

namespace ac6::taa {
inline constexpr size_t kObject=0xbb30;
inline constexpr size_t kIgnore=8,kOn=9,kKind=0xc,kKept=0x5c,kSlack=0x60,kPlaces=0x64,kSharpen=0x6c,kPlace=0x124;
inline constexpr uint32_t kTemporal=4;
inline constexpr uint64_t kLetIn=2000,kLetInCalm=60000;    // milliseconds from one look at the map's table to the next, and when nothing changes
inline constexpr uint64_t kCalm=10000;                     // so long after a change

struct Numbers {
    uint32_t places{};      // 0: the game's own numbers
    float slack{};          // how much the movement of a point may differ, pixels squared
    float sharpen{-1};      // below 0: the map's
    float kept{-1};         // the same
    bool operator==(const Numbers&) const=default;
};
// Sharpening: the maps ask for .2. With 8 places things thinner than a pixel come out as thin as they are, paler than the dots before; .5
// brings some of that back and blurs less while the head turns. At .8 dark edges get a white line before the sky (runs taa-weight-*-42o).
inline constexpr Numbers kUsual{8,.1f,.5f,.95f};
inline constexpr float kGameSlack=.001f;   // set once when the object is made, in no table

[[nodiscard]] inline Numbers parse(std::string_view text) {
    Numbers n=kUsual;
    std::array<float,4> v{};
    size_t count=0;
    while(count<v.size()){
        const auto end=text.find(',');
        const auto part=text.substr(0,end);
        const auto r=std::from_chars(part.data(),part.data()+part.size(),v[count]);
        if(r.ec!=std::errc{} || r.ptr!=part.data()+part.size() || !std::isfinite(v[count]) || v[count]<0) return kUsual;
        ++count;
        if(end==text.npos){ text={}; break; }
        text.remove_prefix(end+1);
    }
    if(!text.empty() || v[0]>64 || v[0]!=std::floor(v[0]) || v[2]>10 || v[3]>1) return kUsual;
    n.places=uint32_t(v[0]);
    if(count>1) n.slack=v[1];
    if(count>2) n.sharpen=v[2];
    if(count>3) n.kept=v[3];
    return n;
}
[[nodiscard]] inline Numbers wanted() {
    static const Numbers value=[]{
        char v[48]{};
        const auto n=GetEnvironmentVariableA("AC6VR_TAA",v,DWORD(sizeof(v)));
        return n && n<sizeof(v)?parse({v,n}):kUsual;
    }();
    return value;
}

template<class T> [[nodiscard]] T at(const unsigned char* object,size_t offset) noexcept { T v; std::memcpy(&v,object+offset,sizeof(v)); return v; }
template<class T> void put(unsigned char* object,size_t offset,T v) noexcept { std::memcpy(object+offset,&v,sizeof(v)); }
// Does it look like that object? Nothing is written into anything else.
[[nodiscard]] inline bool known(const unsigned char* o) noexcept {
    const float kept=at<float>(o,kKept),slack=at<float>(o,kSlack),sharpen=at<float>(o,kSharpen);
    const auto places=at<uint32_t>(o,kPlaces);
    return o[kIgnore]<=1 && o[kOn]<=1 && at<uint32_t>(o,kKind)<=kTemporal && kept>=0 && kept<=1 && slack>=0 && std::isfinite(slack) &&
        places>=1 && places<=64 && sharpen>=0 && sharpen<=10 && at<uint32_t>(o,kPlace)<=64;
}

// Once for every picture, before it is drawn. `on`: AC6VR has switched the smoothing on.
// The game itself never sets +8, so an object that has it is one of ours. There may be several views, each with its own.
class Holder {
    struct Entry { const unsigned char* object{}; uint64_t since{},first{}; };
    std::array<Entry,8> all{};       // when the table was let in last; the oldest gives way
    bool cockpit{};
    uint64_t changed{};              // when the cockpit came or went
public:
    enum class Did { Nothing,Took,Kept,LetIn,GaveBack };
    void scene(bool there,uint64_t milliseconds) noexcept { if(std::exchange(cockpit,there)!=there) changed=milliseconds; }
    Did step(unsigned char* object,uint64_t milliseconds,bool on,const Numbers& n) noexcept {
        if(!object || !known(object)) return Did::Nothing;
        const bool ours=object[kIgnore]==1;
        Entry* e=nullptr;
        for(auto& x:all) if(x.object==object) e=&x;
        if(!on || !n.places || !object[kOn] || at<uint32_t>(object,kKind)!=kTemporal){
            if(!ours && !e) return Did::Nothing;
            if(e) *e={};                      // also when the table has switched it off while it was let in
            put(object,kSlack,kGameSlack);
            object[kIgnore]=0;                // the table brings the rest back with this picture
            return Did::GaveBack;
        }
        if(ours && e && milliseconds-e->since>=(milliseconds-std::max(changed,e->first)<kCalm?kLetIn:kLetInCalm)){
            object[kIgnore]=0;
            return Did::LetIn;
        }
        const bool again=e;
        if(!e){
            e=&all[0];
            for(auto& x:all) if(x.since<e->since) e=&x;
            *e={object,milliseconds,milliseconds};
        }
        if(!ours) e->since=milliseconds;
        object[kIgnore]=1;
        put(object,kPlaces,n.places);
        put(object,kSlack,n.slack);
        if(n.sharpen>=0) put(object,kSharpen,n.sharpen);
        if(n.kept>=0) put(object,kKept,n.kept);
        return again?Did::Kept:Did::Took;
    }
};
inline std::atomic<uint32_t> taken{},given{};    // how often, for the log
// At narrow_view.hpp's first place (0x1422E5C54, the beginning of a picture): r14 is the view.
template<class Registers> Holder::Did beginning(Registers* r,bool on) {
    static Holder holder;
    static std::mutex guard;       // whichever threads begin the pictures
    auto* view=reinterpret_cast<unsigned char*>(r->r14);
    if(!view) return Holder::Did::Nothing;
    std::lock_guard lock(guard);
    const auto now=GetTickCount64();
    holder.scene(now-std::min(now,quality::cockpit.load(std::memory_order_relaxed))<500,now);
    const auto did=holder.step(view+kObject,now,on,wanted());
    if(did==Holder::Did::Took) taken.fetch_add(1,std::memory_order_relaxed);
    if(did==Holder::Did::GaveBack) given.fetch_add(1,std::memory_order_relaxed);
    return did;
}
} // namespace ac6::taa
