#pragma once
#include "hand_line.hpp"
#include <algorithm>
#include <fstream>
#include <sstream>
#include <string_view>
#include <vector>

// Reads hands.tsv of a headset session (src/hand_line.hpp) back into what Cockpit::track, Handle::update and Levers::update take.
//   for(const auto& f:ac6::handreplay::read(path,"/interaction_profiles/valve/index_controller")){
//       levers.toggle=f.toggle;
//       levers.update(f.hands,f.pair());   ...compare with f.held and f.axis
//   }
// The place of a hand is the grip pose of the runtime, before HandHold. The controller is in AC6VR.log ("XR controller hand=").
namespace ac6::handreplay {
struct Frame : handline::Seen {
    unsigned long long ms{};
    // A pair whose anchor() is that of the recording: the seat is in it already. With a cabin that leaned, about the eyes, the seat is needed by itself.
    [[nodiscard]] Pair pair() const {
        Pair p{};p.time=time;p.panel=anchor;
        if(Pair::leans(tilt)){p.panel=Pair::shifted(anchor,scale(home,-1));p.home=home;p.tilt=tilt;}
        return p;
    }
};
inline std::vector<Frame> read(std::istream& in,std::string_view profile={}){
    std::vector<Frame> out;
    std::string text;
    if(!std::getline(in,text)) return out;
    if(!text.empty() && text.back()=='\r') text.pop_back();
    // The recordings until 42p have no seat and no lean: there was none.
    const std::string now=std::string("ms\t")+handline::columns,until42p=now.substr(0,now.find("\tseat_x"));
    const bool leans=text==now;
    if(!leans && text!=until42p) return out;                       // of another version
    while(std::getline(in,text)){
        std::istringstream from(text);
        Frame f;
        int deck=0,toggle=0;
        const auto pose=[&](auto& at,auto& turn){from>>at.x>>at.y>>at.z>>turn.x>>turn.y>>turn.z>>turn.w;};
        from>>f.ms>>f.time>>deck>>toggle;
        f.deck=deck!=0;f.toggle=toggle!=0;
        pose(f.anchor.position,f.anchor.orientation);
        pose(f.head.position,f.head.orientation);
        for(int i=0;i<2;++i){
            auto& h=f.hands[i];
            unsigned is=0;
            from>>is>>h.unseen;
            pose(h.position,h.rotation);
            from>>h.pressure>>h.fingers>>h.trigger>>h.stick.x>>h.stick.y>>f.axis[i].x>>f.axis[i].y;
            h.tracked=is&handline::Tracked;h.oriented=is&handline::Oriented;h.force=is&handline::Force;h.click=is&handline::Click;
            h.primary=is&handline::Primary;h.secondary=is&handline::Secondary;f.held[i]=is&handline::Held;
            h.hold=handhold::of(profile,i);
        }
        for(int i=0;i<2;++i) from>>f.tip[i].x>>f.tip[i].y>>f.tip[i].z>>f.presses[i]>>f.pressed[i].x>>f.pressed[i].y>>f.pressed[i].z;
        from>>f.feel;
        if(leans) pose(f.home,f.tilt);
        if(!from) break;   // the last line of a run that was cut off
        out.push_back(f);
    }
    return out;
}
inline std::vector<Frame> read(const char* path,std::string_view profile={}){std::ifstream in(path);return read(in,profile);}
}
