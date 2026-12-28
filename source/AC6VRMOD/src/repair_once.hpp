#pragma once
// The repair kit has two places (BACKLOG 144): the key REPAIR KIT before the right stick, and the left hand on its stick, with the
// thumb. For the game both are the D-pad's up, and there are three kits to a sortie: what comes from the
// two at once, or from the second while the first has only just asked, is one. Each by itself is as ever, also twice in a row.
#include "stereo.hpp"
#include <cstdint>

namespace ac6 {
class RepairOnce {
    static constexpr XrTime window=1'000'000'000;     // after the press of one the other does not count for so long
    bool down[2]{true,true};    // held since before: not until it was let go once
    int owner=-1;               // whose press it is that the game gets, -1 none
    int last=-1;
    XrTime at{};
public:
    enum From : int {Hand,Key};
    // Once for each pair of pictures. `hand`, `key`: what the two say.
    void step(bool hand,bool key,XrTime now){
        const bool say[2]{hand,key};
        if(owner>=0 && !say[owner]) owner=-1;
        for(const int i:{Hand,Key}){
            const bool fresh=say[i] && !down[i];
            down[i]=say[i];
            if(!fresh || owner>=0 || (last==1-i && now>=at && now-at<window)) continue;
            owner=last=i;
            at=now;
        }
    }
    bool asks() const {return owner>=0;}
};
} // namespace ac6
