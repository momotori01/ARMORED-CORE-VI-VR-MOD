#pragma once
#include "controls.hpp"
// MAIN POWER on the right deck: BATT A, BATT B and MAIN BUS with their sockets and lamps stand closer together, further in
// and further ahead than in the bought cabin. There the right stick hid two of the three from the seat (BACKLOG 56).
// All three can be seen past the stick and the hand on it, and are further from the stick than before (docs/start_labels.md).
// The pieces move in what is drawn. The mesh itself stays the measure of the stock cabin (near shade, spark mounts).
namespace ac6 {
struct StartDeck {
    // The middles of the three, and the depth of their pins and of their lamps. Seat metres.
    static constexpr float at[3]={.3325f,.3650f,.3975f},pin=.278281f,lamp=.3040f;
    static constexpr float ahead=.0225f;                      // the pins, from the stock place: their hinge too
    struct Piece {unsigned first,end;int which;float x,z;};   // triangles of AC6CAB03, and the way they go
    static constexpr Piece pieces[]={
        {32662,32680,0,-.00845f,.0225f},{32818,32836,1,-.03335f,.0225f},{32800,32818,2,-.058518f,.0225f}, // pins
        {21789,21883,0,-.00845f,.0225f},{21883,21977,1,-.03335f,.0225f},{21977,22071,2,-.058518f,.0225f}, // sockets
        {32680,32720,0,-.00715f,.0125f},{32720,32760,1,-.03275f,.0125f},{32760,32800,2,-.05835f,.0125f}   // lamps
    };
    template<class Vertex> static bool move(Vertex* v,size_t count) noexcept {
        if(!v || count<size_t(pieces[3].first)*3) return false;
        for(const auto& p:pieces) if(size_t(p.end)*3>count) return false;
        for(const auto& p:pieces) for(size_t i=size_t(p.first)*3;i<size_t(p.end)*3;++i){v[i].pos.x+=p.x;v[i].pos.z+=p.z;}
        return true;
    }
};
} // namespace ac6
