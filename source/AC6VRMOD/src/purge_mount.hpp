#pragma once
#include "aux_switches.hpp"
#include <vector>

namespace ac6 {
// Reclassify the stock left-hand controls in place. The CAB03 export keeps
// both the original left throttle recess and the mirrored right stick socket.
struct PurgeMount {
    struct Vertex {Vec pos,normal;float u,v,part;};
    static_assert(sizeof(Vertex)==9*sizeof(float));
    static constexpr unsigned stockVertices=63638*3;
    static constexpr unsigned firstPlate=20643,endPlate=20752;
    static constexpr unsigned rockers[]={31408,31362,31316,32616};
    static constexpr AuxSwitches::Slot slots[]={
        AuxSwitches::RightShoulder,AuxSwitches::LeftShoulder,
        AuxSwitches::RightArm,AuxSwitches::LeftArm
    };
    static bool map(std::vector<Vertex>& mesh){
        if(mesh.size()!=stockVertices) return false;
        for(int row=0;row<4;++row){
            Vec centre=AuxSwitches::buttons[slots[row]];
            for(unsigned j=3*rockers[row];j<3*(rockers[row]+46);++j){
                auto& v=mesh[j];
                auto d=minus(v.pos,centre);
                if(v.part!=0 || std::abs(d.x)>.009f || std::abs(d.z)>.040f ||
                   v.pos.y<.497f || v.pos.y>.526f) return false;
                v.part=float(26+slots[row]);
            }
        }
        // Close both channels using their existing floors and chamfers.
        // Retain the outer bevel, fasteners and the labels below the stick.
        for(unsigned j=3*firstPlate;j<3*endPlate;j+=3){
            bool inset=true;
            for(unsigned k=j;k<j+3;++k){
                auto p=mesh[k].pos;
                inset&=p.z>.039f && p.z<.240f && p.x>-.427f && p.x<-.327f;
            }
            if(!inset) continue;
            for(unsigned k=j;k<j+3;++k){
                auto& v=mesh[k];
                v.pos.y=.513461f;
                v.normal={0,1,0};
                // Use the uninterrupted paint strip beside the recess. UVs
                // inside the original holes reference other parts of the atlas.
                v.u=.46727f-.5236f*v.pos.z;
                v.v=.578f+(-v.pos.x-.327f)*.066f;
            }
        }
        return true;
    }
};
} // namespace ac6
