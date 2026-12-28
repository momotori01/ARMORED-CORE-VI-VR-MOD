#pragma once
#include <cstdint>

namespace ac6 {
// Submitted indexed draws for one frame. A match is a layout candidate only,
// never proof of buffer contents. The caller owns submission order and reset.
class CoreIdentity {
    struct Layout { unsigned model,vertices,next,indices; };
    static constexpr Layout layouts[]={
#define AC6_LAYOUT(id,vb,next,indices) {id,vb,next,indices},
#include "stock_layouts.inc"
#undef AC6_LAYOUT
    };
    static constexpr unsigned size=sizeof(layouts)/sizeof(layouts[0]);
    static_assert(size>0 && size<=32);
    // For each packed buffer remember which layouts have an observed next
    // block and which would contain another index block inside their vertices.
    // This also works if a later pass submits the second block first.
    struct Blocks {
        std::uint64_t buffer;
        unsigned confirmed,interrupted;
    };
    static constexpr unsigned capacity=64;
    Blocks blocks[capacity]{};
    unsigned used{},candidate=size;
    std::uint64_t source{};
    bool ambiguous{};

public:
    void reset() noexcept {
        used=0;
        candidate=size;
        source=0;
        ambiguous=false;
    }

    void observe(std::uint64_t vb,std::uint64_t vbOffset,unsigned stride,
                 std::uint64_t ib,std::uint64_t ibOffset,unsigned indexBytes,
                 unsigned first,unsigned count,int base) noexcept {
        if(ambiguous || !vb || vb!=ib || ibOffset || indexBytes!=2 || base ||
           !stride || !count || count%3 || vbOffset>0xffffffffu ||
           (std::uint64_t(first)+count)*2>vbOffset) return;
        if(first==0){
            if(stride!=44) return;
            for(unsigned i=0;i<size;++i){
                if(layouts[i].vertices!=vbOffset || layouts[i].indices!=count) continue;
                // Repeated material passes on one resource are harmless.
                // Two possible preview objects are not distinguishable here.
                if(source && (source!=vb || candidate!=i)){ambiguous=true;return;}
                source=vb;
                candidate=i;
            }
            return;
        }
        const std::uint64_t start=std::uint64_t(first)*2;
        unsigned hit=0,inside=0;
        for(unsigned i=0;i<size;++i){
            const auto& layout=layouts[i];
            if(start<=layout.vertices || start>layout.next) continue;
            if(start<layout.next) inside|=1u<<i;
            else if(stride==36) hit|=1u<<i;
        }
        if(!(hit|inside)) return;
        for(unsigned i=0;i<used;++i){
            if(blocks[i].buffer!=vb) continue;
            blocks[i].confirmed|=hit;
            blocks[i].interrupted|=inside;
            return;
        }
        if(used==capacity){ambiguous=true;return;}
        blocks[used++]={vb,hit,inside};
    }

    std::uint64_t buffer() const noexcept {return model()?source:0;}
    unsigned model() const noexcept {
        if(ambiguous || candidate==size) return 0;
        const unsigned mask=1u<<candidate;
        for(unsigned i=0;i<used;++i){
            const auto& b=blocks[i];
            if(b.buffer==source && (b.confirmed & mask) && !(b.interrupted & mask))
                return layouts[candidate].model;
        }
        return 0;
    }
};
} // namespace ac6
