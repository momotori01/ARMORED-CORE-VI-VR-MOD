#pragma once
#include "controls.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

// How much light reaches a place in the cabin, worked out beforehand for the stock AC6CAB03 cabin and kept in two
// pictures with depth (tools/near_shade_bake.cpp writes them, src/cockpit_near.hpp reads them in the shader):
//   distance  R8, the distance to the nearest surface up to `range`. The cabin first, then the seat, one after the
//             other in z: the seat is looked up where it was before it slid (SeatHome).
//   share     RGBA8, how much of the monitor a surface facing +x -x +y -y sees, then in the second half of z
//             +z -z, all directions, free. The seat is in it at its stock place.
// Whatever moves on its own (sticks, switches, caps, the ejection ring) is in neither, so nothing dark stays behind
// when it moves. The sticks are added from their present tilt.
namespace ac6 {
struct NearField {
    struct Grid {
        float origin[3]{},step{};   // centre of the first cell, metres in the cabin; cells are cubes
        uint32_t size[3]{};
        size_t cells() const {return size_t(size[0])*size[1]*size[2];}
        bool sane() const {
            if(!(step>=.005f && step<=.08f)) return false;
            for(int k=0;k<3;++k) if(size[k]<2 || size[k]>512 || !std::isfinite(origin[k])) return false;
            return true;
        }
    };
    struct Header {
        char tag[8]{'A','C','6','N','E','A','R','1'};
        uint64_t shape{};           // of the mapped mesh, below
        float range{};              // metres at 255
        float lift{};               // see outsideShare
        float weight[4]{};          // see nearShade
        Grid cabin,seat,share;
    } head;
    std::vector<unsigned char> distance,share;
    static constexpr float taps[4]={.022f,.05f,.10f,.18f}; // metres along the normal
    static constexpr float lampSoft=5.f;        // one over the tangent of half the width of the light
    // The stick as a round bar about its pivot (Cockpit's vs(), parts 1 and 3): low and high end, radius.
    static constexpr Vec stickPivot{.369f,.499f,.155f},stickLow{.362f,.515f,.145f},stickHigh{.372f,.735f,.161f};
    static constexpr float stickRadius=.021f;

    // The distance picture has one width and height for both blocks.
    uint32_t across(int k) const {return std::max(head.cabin.size[k],head.seat.size[k]);}
    uint32_t depth() const {return head.cabin.size[2]+head.seat.size[2];}
    size_t distanceBytes() const {return size_t(across(0))*across(1)*depth();}
    size_t shareBytes() const {return head.share.cells()*8;}

    // Positions and part numbers after every mapping, in words. A cabin of another shape gets no shade at all.
    template<class V> static uint64_t shapeOf(const V* mesh,size_t count){
        static_assert(sizeof(V)==36);
        uint64_t h=14695981039346656037ull;
        for(size_t i=0;i<count;++i){
            uint32_t w[9]; std::memcpy(w,mesh+i,36);
            for(int k:{0,1,2,8}){h^=w[k];h*=1099511628211ull;}
        }
        return h;
    }
    bool sane() const {
        return !std::memcmp(head.tag,"AC6NEAR1",8) && head.cabin.sane() && head.seat.sane() && head.share.sane() &&
               head.range>.05f && head.range<2.f && head.lift>=0 && head.lift<=2 && head.cabin.step==head.seat.step;
    }
    bool read(std::istream& in){
        Header h;
        if(!in.read(reinterpret_cast<char*>(&h),sizeof(h))) return false;
        head=h;
        if(!sane() || distanceBytes()>16u<<20 || shareBytes()>16u<<20) return false;
        distance.resize(distanceBytes()); share.resize(shareBytes());
        return in.read(reinterpret_cast<char*>(distance.data()),std::streamsize(distance.size())) &&
               in.read(reinterpret_cast<char*>(share.data()),std::streamsize(share.size())) &&
               in.peek()==std::char_traits<char>::eof();
    }
    bool write(std::ostream& out) const {
        out.write(reinterpret_cast<const char*>(&head),sizeof(head));
        out.write(reinterpret_cast<const char*>(distance.data()),std::streamsize(distance.size()));
        out.write(reinterpret_cast<const char*>(share.data()),std::streamsize(share.size()));
        return bool(out);
    }
};
} // namespace ac6
