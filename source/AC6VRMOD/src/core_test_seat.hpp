#pragma once
#include "ac6_body.hpp"
#include "core_training_pose.hpp"
#include <string_view>

// AC TEST only (AC6VR_TEST_CORE_HIDE=1). The training seat takes its pose from
// the core's own draw calls, so hiding the core also took the seat away: live
// 2026-12-22 15:57, core main draws 4 -> 1 and G-buffer 1 -> 0 at frame 9945,
// trial closed as "incomplete" after two seat frames.
//
// While the core is still drawn, every drawn pose is compared with the one the
// actor matrix in game memory predicts. Only after kAgree matches in a row may
// that matrix carry the last drawn pose through frames whose core is hidden.
// The headset path never comes here: its seat is read from memory already.
namespace ac6::coretest {
struct Actor {
    uintptr_t player{};  // identity only, never dereferenced later
    Camera axes{};       // model matrix rows and position, as in game memory
};
[[nodiscard]] inline std::optional<Actor> actor(const mem::Memory& m) noexcept {
    const auto player=mem::localPlayer(m);
    const auto ctrl=player?mem::chrCtrl(m,player):0;
    float v[16];
    if(!ctrl || !mem::get(m,ctrl+body::off::Ctrl_ModelMatrix,v)) return {};
    Actor a{player,{{v[0],v[1],v[2]},{v[4],v[5],v[6]},{v[8],v[9],v[10]},{v[12],v[13],v[14]}}};
    if(!a.axes.usable()) return {};
    return a;
}
class SeatPose {
    std::optional<corepose::Candidate> kept;
    Actor from{};
    unsigned agreed{},used{};
    static corepose::Candidate carry(corepose::Candidate c,const Camera& a,const Camera& b,uint64_t frame) noexcept {
        auto turn=[&](Vec d){
            return plus(plus(scale(b.right,dot(d,a.right)),scale(b.up,dot(d,a.up))),scale(b.forward,dot(d,a.forward)));
        };
        auto move=[&](Vec p){return plus(b.position,turn(minus(p,a.position)));};
        c.frame=frame;
        c.spine={turn(c.spine.right),turn(c.spine.up),turn(c.spine.forward),move(c.spine.position)};
        for(Vec* p:{&c.eye,&c.neck,&c.head,&c.left,&c.right}) *p=move(*p);
        return c;
    }
    static bool within(Vec a,Vec b,float limit) noexcept {
        const Vec d=minus(a,b);
        return finite(d) && dot(d,d)<=limit*limit;
    }
public:
    static constexpr unsigned kAgree=32;
    static constexpr float kMetres=.05f,kTurn=.01f;
    [[nodiscard]] unsigned agreement() const noexcept {return agreed;}
    [[nodiscard]] unsigned carried() const noexcept {return used;}
    // `hidden`: the core switch reports the core as hidden on this frame.
    [[nodiscard]] std::optional<corepose::Candidate> next(const std::optional<corepose::Candidate>& drawn,
            const std::optional<Actor>& now,uint64_t frame,bool hidden) noexcept {
        if(drawn){
            if(!now){agreed=0;kept.reset();return drawn;}
            bool same=false;
            if(kept && kept->model==drawn->model && from.player==now->player){
                const auto guess=carry(*kept,from.axes,now->axes,frame);
                same=within(guess.eye,drawn->eye,kMetres) && within(guess.spine.forward,drawn->spine.forward,kTurn) &&
                     within(guess.spine.up,drawn->spine.up,kTurn);
            }
            agreed=same?agreed+1:0;
            kept=drawn;
            from=*now;
            return drawn;
        }
        if(!hidden || agreed<kAgree || !kept || !now || now->player!=from.player) return {};
        ++used;
        return carry(*kept,from.axes,now->axes,frame);
    }
};
[[nodiscard]] inline bool hidden(const char* coreExterior) noexcept {
    const std::string_view s=coreExterior?coreExterior:"";
    return s=="hidden" || s=="held" || s=="reasserted";
}
} // namespace ac6::coretest
