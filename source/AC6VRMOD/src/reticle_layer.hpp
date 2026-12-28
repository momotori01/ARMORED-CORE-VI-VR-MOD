#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <span>

// AC TEST diagnostic. The source is the actual group command stream on
// private black, never a game frame, screen-space box or chroma key.
// A,B,C are immediately before draws 94,96,97 respectively. A must be
// transparent black under ALL changed pixels. C is then the group's own
// output, including additive RGB with zero alpha. The final HUD may veto
// publication but is never used to populate the layer.
namespace huddelta::reticle {
struct View {
    unsigned frame, width, height;
    int64_t qpc;
    unsigned first, second, additive;
    std::span<const uint32_t> rgba; // original positions, tightly packed RGBA8
    std::span<const uint32_t> changed; // same lifetime, strictly increasing indexes
};
// Synchronous observation only. The source frame is already retired.
// This is NOT a MarkerLayer::removedFromHud proof or a live XR packet.
using Sink=void(*)(const View&) noexcept;
enum class Status { idle, collecting, ready, overlap, erased, excessive, incomplete,
                    invalidFinal, covered, unavailable, cancelled };
inline const char* name(Status s) noexcept {
    switch(s){
    case Status::ready:return "ready";
    case Status::overlap:return "nonempty-underlay-or-overlap";
    case Status::erased:return "erased";
    case Status::excessive:return "excessive";
    case Status::invalidFinal:return "wrong-final";
    case Status::covered:return "covered";
    case Status::unavailable:return "unavailable";
    case Status::cancelled:return "cancelled";
    default:return "incomplete";
    }
}
struct Final {
    unsigned frame{},width{},height{},pitch{};
    int64_t qpc{};
    size_t plane{};
    std::span<const unsigned char> bytes;
};
struct Evidence {
    unsigned compared{},blackMismatch{},whiteMismatch{},whiteVsOver{};
};
class Draft {
    // Bounded diagnostic, well above the measured ~700 pixels. An unknown
    // large pass fails as a unit, and never spills into a different widget.
    static constexpr unsigned limit=16384;
    std::unique_ptr<uint32_t[]> image;
    std::array<uint32_t,limit> indexes;
    unsigned frame{},width{},height{},batchStart{},rows{},aCount{},bCount{},additive{};
    Evidence stats{};
    int64_t qpc{};
    Status state=Status::idle;
    Status close(Status reason) noexcept {
        state=reason;
        image.reset();
        return state;
    }
public:
    Status status()const noexcept{return state;}
    Evidence evidence()const noexcept{return stats;}
    void cancel() noexcept {close(Status::cancelled);}
    bool begin(unsigned id,int64_t time,unsigned w,unsigned h) noexcept {
        if(state!=Status::idle || !id || time<=0 || !w || !h || w>1920 || h>1080)return false;
        frame=id;qpc=time;width=w;height=h;
        image.reset(new(std::nothrow) uint32_t[size_t(w)*h]);
        state=image?Status::collecting:Status::unavailable;
        return bool(image);
    }
    // Zero only the current scan batch. No synchronous full-frame clear.
    void lines(unsigned id,unsigned w,unsigned h,unsigned start,unsigned end) noexcept {
        if(state!=Status::collecting)return;
        if(id!=frame || w!=width || h!=height || start!=rows || end<=start || end>height){
            close(Status::incomplete);return;
        }
        std::fill_n(image.get()+size_t(start)*w,size_t(end-start)*w,0u);
        batchStart=start;rows=end;
    }
    void note(unsigned x,unsigned y,uint32_t a,uint32_t b,uint32_t c) noexcept {
        if(state!=Status::collecting || (a==b && b==c))return;
        const unsigned count=aCount+bCount;
        if(count==limit){close(Status::excessive);return;}
        if(a!=0 || (a!=b && b!=c)){close(Status::overlap);return;}
        if(!c){close(Status::erased);return;}
        const unsigned i=y*width+x;
        if(x>=width || y<batchStart || y>=rows || (count && indexes[count-1]>=i)){
            close(Status::incomplete);return;
        }
        indexes[count]=i;
        image[i]=c;
        aCount+=a!=b;bCount+=b!=c;
        additive+=(c>>24)==0;
    }
    Status finish(const Final& final,unsigned first,unsigned second,Sink sink) noexcept {
        if(!sink && state==Status::collecting)return close(Status::incomplete);
        return finishInto(final,first,second,sink);
    }
    // Internal consumer can bind state without a process-global callback.
    template<class Receive>
    Status finishInto(const Final& final,unsigned first,unsigned second,Receive sink) noexcept {
        if(state!=Status::collecting)return state;
        if(rows!=height || !first || !second || aCount!=first || bCount!=second)
            return close(Status::incomplete);
        if(frame!=final.frame || qpc!=final.qpc || width!=final.width || height!=final.height ||
           final.pitch<4*width || final.pitch>8192 || final.plane<size_t(height)*final.pitch ||
           final.plane>final.bytes.size()/2)return close(Status::invalidFinal);
        for(unsigned n=0;n<aCount+bCount;++n){
            const auto i=indexes[n];
            auto pixel=final.bytes.data()+size_t(i/width)*final.pitch+(i%width)*4;
            uint32_t black{},white{};
            std::memcpy(&black,pixel,4);
            std::memcpy(&white,pixel+final.plane,4);
            // Both backgrounds must agree with the observed stationary lock
            // profile. Any disagreement rejects the WHOLE diagnostic.
            const uint32_t src=image[i];
            ++stats.compared;
            stats.blackMismatch+=black!=src;
            stats.whiteMismatch+=white!=0xffffffffu;
            // Count RGB differences against ONE / INV_SRC_ALPHA over white.
            // A saturated white sample alone does not identify the blend op.
            const unsigned remainder=255u-(src>>24);
            auto over=[&](unsigned shift){
                return std::min(255u,((src>>shift)&255u)+remainder)<<shift;
            };
            stats.whiteVsOver+=(white&0xffffffu)!=(over(0)|over(8)|over(16));
        }
        if(stats.blackMismatch || stats.whiteMismatch)return close(Status::covered);
        state=Status::ready;
        sink(View{frame,width,height,qpc,aCount,bCount,additive,{image.get(),size_t(width)*height},
                  {indexes.data(),size_t(aCount)+bCount}});
        return close(Status::ready);
    }
};
} // namespace huddelta::reticle
