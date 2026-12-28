#pragma once
#include "controls.hpp"
#include <cstdio>
#include <string>

// hands.tsv of a headset session (hmd_record.hpp): both hands as the levers and switches of the cabin got them, every frame.
// A made-up hand has missed what a real one does more than once (12-24): tests/hand_replay.hpp plays these lines again.
namespace ac6::handline {
// Bits of `is`.
enum : unsigned {Tracked=1,Oriented=2,Force=4,Click=8,Primary=16,Secondary=32,Held=64};
struct Seen {
    XrTime time{};
    XrPosef anchor{{0,0,0,1},{0,0,0}},head{{0,0,0,1},{0,0,0}};   // Pair::anchor(), with the seat; the left eye
    bool deck{},toggle{};                 // the levers work; GRIP TOGGLE
    HandInput hands[2]{};
    bool held[2]{};                       // the hand is on the stick after this frame
    XrVector2f axis[2]{};                 // and what the stick says
    Vec tip[2]{};                         // the tip of the forefinger as it is drawn, in the seat
    unsigned presses[2]{};                // how often this hand has worked something (SwitchFeel::click)
    Vec pressed[2]{};                     // and where the last of it stands, in the seat
    int feel=1;                           // of the keys: 0 light, 1 as it is, 2 heavy
    Vec home{};                           // Pair::home, which is in `anchor` already
    Rot tilt{0,0,0,1};                    // Pair::tilt: how the cabin leaned that both hands saw (PITCH LOCK)
    [[nodiscard]] bool any() const {return hands[0].tracked || hands[1].tracked || held[0] || held[1] || hands[0].unseen>0 || hands[1].unseen>0;}
};
// After `ms`. Metres and quaternions of the runtime, with five places: a hundredth of a millimetre.
inline constexpr char columns[]=
    "time\tdeck\ttoggle\tax\tay\taz\taqx\taqy\taqz\taqw\thx\thy\thz\thqx\thqy\thqz\thqw\t"
    "L_is\tL_unseen\tL_x\tL_y\tL_z\tL_qx\tL_qy\tL_qz\tL_qw\tL_grip\tL_fingers\tL_trigger\tL_sx\tL_sy\tL_right\tL_ahead\t"
    "R_is\tR_unseen\tR_x\tR_y\tR_z\tR_qx\tR_qy\tR_qz\tR_qw\tR_grip\tR_fingers\tR_trigger\tR_sx\tR_sy\tR_right\tR_ahead\t"
    "L_tx\tL_ty\tL_tz\tL_presses\tL_px\tL_py\tL_pz\tR_tx\tR_ty\tR_tz\tR_presses\tR_px\tR_py\tR_pz\tfeel\t"
    "seat_x\tseat_y\tseat_z\tlean_x\tlean_y\tlean_z\tlean_w";
inline std::string line(const Seen& s){
    std::string out;
    out.reserve(640);
    char b[40];
    const auto put=[&](const char* form,auto v){std::snprintf(b,sizeof b,form,v);if(!out.empty()) out+='\t';out+=b;};
    const auto pose=[&](const auto& at,const auto& turn){
        for(const float v:{at.x,at.y,at.z,turn.x,turn.y,turn.z,turn.w}) put("%.5f",double(v));
    };
    put("%lld",static_cast<long long>(s.time));put("%d",int(s.deck));put("%d",int(s.toggle));
    pose(s.anchor.position,s.anchor.orientation);
    pose(s.head.position,s.head.orientation);
    for(int i=0;i<2;++i){
        const auto& h=s.hands[i];
        put("%u",(h.tracked?Tracked:0u)|(h.oriented?Oriented:0u)|(h.force?Force:0u)|(h.click?Click:0u)|(h.primary?Primary:0u)|
                 (h.secondary?Secondary:0u)|(s.held[i]?Held:0u));
        put("%.4f",double(h.unseen));
        pose(h.position,h.rotation);
        for(const float v:{h.pressure,h.fingers,h.trigger,h.stick.x,h.stick.y,s.axis[i].x,s.axis[i].y}) put("%.4f",double(v));
    }
    const auto place=[&](const Vec& v){for(const float f:{v.x,v.y,v.z}) put("%.5f",double(f));};
    for(int i=0;i<2;++i){place(s.tip[i]);put("%u",s.presses[i]);place(s.pressed[i]);}
    put("%d",s.feel);
    pose(s.home,s.tilt);
    return out;
}
}
