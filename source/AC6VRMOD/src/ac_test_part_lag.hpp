#pragma once
#include "core_part_shape.hpp"
#include "core_training_pose.hpp"
#include "training_view.hpp"
#include <string_view>

// Optional AC TEST diagnostic only. Retimes one already-due preview,
// never arms a survey, schedules extra readbacks or changes a view.
namespace ac6::partlag {
inline thread_local unsigned savedFrame{};
inline bool requested() noexcept {
    static const bool active=[]{
        wchar_t value[4]{};
        return GetEnvironmentVariableW(L"AC6VR_TEST_PART_LAG",value,4)==1 && value[0]==L'1';
    }();
    return active;
}
inline bool complete(const partshape::Batch& b,unsigned frame,bool gap) noexcept {
    if(!frame || gap || b.lost || !b.used || b.used>b.rows.size())return false;
    unsigned gen[4]{};
    for(unsigned i=0;i<b.used;++i){
        const auto& p=b.rows[i];
        if(!p.vs || !p.ps || p.stamp!=frame || p.partial)return false;
        if(std::string_view(p.vs)!="Gbuf")continue;
        const unsigned j=p.offset==303728?0:p.offset==416144?1:p.offset==152128?2:p.offset==1064192?3:4;
        if(j==4)continue;
        const auto& t=p.targets;
        if(gen[j] || !p.generation || !p.list || !p.draw || std::string_view(p.ps)!="Gbuf" ||
           !t.known || t.stamp!=frame || t.count!=5 || t.color.w!=1920 || t.color.h!=1080 ||
           t.depth.w!=1920 || t.depth.h!=1080 || p.view.stamp!=frame ||
           p.view.width!=1920 || p.view.height!=1080)return false;
        gen[j]=p.generation;
    }
    return gen[0] && gen[1] && gen[2] && gen[2]==gen[3] &&
           gen[0]!=gen[1] && gen[0]!=gen[2] && gen[1]!=gen[2];
}
enum class Action { regular, hold, align };
inline Action decide(unsigned frame,uint64_t source,uint64_t elapsed,uint64_t overdue,
                     unsigned sampled,const Camera& old,const corepose::Candidate* pose) noexcept {
    // PID33128: preview 5 due at 5191 ms makes preview 6 ineligible at
    // the first rear overlap (5828 ms). Reserve that already-due slot.
    // PID50348: preserve preview 5 due at 4941 ms and wait for preview 6.
    // Do not extend the recording, shorten the interval or add a preview.
    if(overdue>elapsed)return Action::regular;
    const auto due=elapsed-overdue;
    const bool early=due>=5100 && due<5600;
    if(!frame || !source || source!=frame-1 || elapsed>=6250 ||
       (early?overdue>=900:(elapsed<5600 || overdue>=400)) ||
       !pose || pose->frame!=frame || pose->model!=8070 || !trainingview::groundSeat(old))
        return Action::regular;
    auto current=pose->spine;current.position=pose->eye;
    if(!trainingview::groundSeat(current))return Action::regular;
    const auto delta=minus(current.position,old.position);
    // The rear proxy starts at raw Z=.4375, nominal eye Z=.157217.
    // Require straight translation. Rotate/side-only cases are separate.
    if(elapsed>=5600 && sampled==frame && dot(delta,current.forward)>.280283f &&
       std::abs(dot(delta,current.right))<=.125f && dot(old.forward,current.forward)>.999f)
        return Action::align;
    return Action::hold;
}
}
