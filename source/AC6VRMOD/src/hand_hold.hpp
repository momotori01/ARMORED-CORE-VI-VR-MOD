#pragma once
#include "body_size.hpp"
#include "stereo.hpp"
#include <string_view>

namespace ac6 {
// How a hand lies on its controller: from the grip pose of OpenXR to the glove in the picture. The -Z of a grip pose runs
// along the handle, from the little finger to the thumb, and on a controller that is held at ease it points up. The fingers
// of the glove were laid along it before, 62 degrees too far up.
// How the hand is turned is the user's own Enshrouded VR MOD (EVR_GRIP_TRIM 4.47,-59.27,3.61 and the hand it shows, measured
// from its recorded skeleton): the wrist to the middle knuckle 54.6 degrees below the handle's -Z, the palm to the other hand.
// Where it is, the middle between the wrist and the middle knuckle, comes from the user's EDF6 VR MOD, where the hand is set by eye on
// the controller itself: on an Index .0496 right, .0365 up, -.0031 ahead, on a Touch .0468, .0321, -.0038. SteamVR's own poses
// of a hand (vr_glove_right_poses, touch_poses_right) have it 39 and 22 mm nearer to the little finger. So it was here, and a hand
// that stood on a desk on its edge was drawn "about 3 cm" too low (BACKLOG 132). Between the two words of the user, 5 mm below the
// place of EDF6, whose glove is another one. On a Touch, whose grip pose stands 15 degrees steeper in the controller, SteamVR and
// EDF6 have the fingers 60 degrees below. For a wand there is only SteamVR's hand (vivewand_hand_poses).
struct HandHold {
    // Of the glove, in the controller: to the right, up, ahead. As it is: the glove is laid on the grip pose itself.
    Vec right{1,0,0},up{0,1,0},forward{0,0,1},at{};
    // The middle of the palm in the glove, of the hand of 190 cm. A smaller hand is smaller about that: it is the palm that lies on
    // the controller (body_size.hpp).
    Vec palm{};
    Vec place() const {
        return plus(at,scale(plus(scale(right,palm.x),plus(scale(up,palm.y),scale(forward,palm.z))),1-bodysize::scale()));
    }
    // The basis of a glove whose frame is that of the grip pose.
    Camera lay(const Camera& grip) const {
        const auto in=[&](Vec v){return plus(scale(grip.right,v.x),plus(scale(grip.up,v.y),scale(grip.forward,v.z)));};
        return {in(right),in(up),in(forward),plus(grip.position,in(place()))};
    }
    // The other way: the grip pose that shows this glove. For made-up hands.
    Camera grip(const Camera& glove) const {
        const Vec r{right.x,up.x,forward.x},u{right.y,up.y,forward.y},f{right.z,up.z,forward.z};
        const auto in=[&](Vec v){return plus(scale(glove.right,v.x),plus(scale(glove.up,v.y),scale(glove.forward,v.z)));};
        Camera out{in(r),in(u),in(f),{}};
        const Vec from=place();
        out.position=minus(glove.position,plus(scale(out.right,from.x),plus(scale(out.up,from.y),scale(out.forward,from.z))));
        return out;
    }
};
namespace handhold {
// For the right hand. The left one is its mirror image.
inline constexpr Vec palm{.0202f,-.0133f,-.0367f};
inline constexpr HandHold index{{.98887f,.09124f,.11748f},{-.14610f,.44723f,.88241f},{.02797f,-.88975f,.45558f},{.02877f,.00513f,.01894f},palm};
inline constexpr HandHold touch{{.98887f,.07912f,.12596f},{-.14610f,.35738f,.92246f},{.02797f,-.93060f,.36496f},{.02597f,-.00131f,.01501f},palm};
// A wand has the grip pose of the Index, and is held further down. The motion controllers of Windows are in none of
// the sources: as the wand, whose handle is as straight.
inline constexpr HandHold wand{{.98887f,.09124f,.11748f},{-.14610f,.44723f,.88241f},{.02797f,-.88975f,.45558f},{.02527f,-.00193f,.00086f},palm};

constexpr HandHold mirrored(HandHold h){
    h.right.y=-h.right.y;h.right.z=-h.right.z;
    h.up.x=-h.up.x;h.forward.x=-h.forward.x;h.at.x=-h.at.x;h.palm.x=-h.palm.x;
    return h;
}
// By the interaction profile the runtime names. One it does not name: as an Index, a hand is never laid along the handle.
constexpr HandHold of(std::string_view profile,int hand){
    const auto has=[&](std::string_view what){return profile.find(what)!=std::string_view::npos;};
    const HandHold h=has("/oculus/")?touch:has("/htc/vive_controller") || has("/microsoft/motion_controller")?wand:index;
    return hand?h:mirrored(h);
}
}
}
