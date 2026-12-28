#pragma once
#include "core_moving_mount.hpp"
#include <charconv>
#include <string_view>

// OPERATION diagnostics. The only inter-Present state is the previous
// measurement stamp. The early eye expires with the current actor collector.
namespace ac6::movingtrace {
struct Early {
    uint64_t frame{};
    int64_t ready{};
    Camera eye{};
};
struct Interval {
    movingmount::Window window{};
    Early early{};
};
struct Cursor {
    uint64_t previousFrame{};
    int64_t previousQpc{};
    Early pending{};
    Interval advance(bool enabled,bool arm,bool continuous,uint64_t frame,int64_t qpc)noexcept{
        Interval i{};
        if(enabled && arm){
            if(continuous){
                i.window={frame,previousFrame,previousQpc,qpc,0,actortiming::frequency(),true};
                i.early=pending;
            }
            previousFrame=frame;previousQpc=qpc;
        }else{previousFrame=0;previousQpc=0;}
        pending={};
        return i;
    }
};
struct Result {
    const char* status="missing";
    bool candidate{},sameSeat{},sameEye{};
    std::optional<movingmount::Overlay> overlay;
};
inline bool equal(const Camera& a,const Camera& b)noexcept{
    return receipt::equal(a.position,b.position) && receipt::equal(a.forward,b.forward) &&
           receipt::equal(a.up,b.up) && receipt::equal(a.right,b.right);
}
inline Result measure(const Interval& i,const coreactors::Frame& frame,bool paired,
                      const corepose::Candidate* current,uint64_t generation,
                      const receipt::Sample& s){
    Result result{};
    if(!i.window.operation || !current)return result;
    result.candidate=true;
    result.sameSeat=s.finalSeat && receipt::identical(s.seat,*current);
    auto rejected=movingmount::renderNow(i.window,frame,paired,*current,generation,s,
        [&](const movingmount::Overlay& v){
            result.sameEye=i.early.frame==v.key.frame && i.early.ready==s.mountReady &&
                           equal(i.early.eye,v.eye);
            if(result.sameEye && result.sameSeat)result.overlay=v;
        });
    constexpr const char* labels[]{"ok","window","pair","key","selector","clock","stale","axes","geometry","gap"};
    static_assert(std::size(labels)==size_t(movingmount::Reject::gap)+1);
    result.status=labels[size_t(rejected)];
    if(rejected==movingmount::Reject::ok && !result.overlay)result.status="early-mismatch";
    return result;
}
// Called synchronously on Present after releasing the collector lock.
// No diagnostics are run from the camera, input, command or VR submit paths.
inline void record(const std::wstring& folder,const Interval& i,unsigned sample,
                   const coreactors::Frame& frame,bool paired,const corepose::Candidate* current,
                   uint64_t generation,const receipt::Sample& s)noexcept{
    static std::ofstream stream;
    static bool failed{};
    static unsigned count{};
    if(!i.window.operation || failed || count>=65536)return;
    try{
        const auto r=measure(i,frame,paired,current,generation,s);
        const auto& w=i.window;
        const auto& a=frame.rows[0];
        if(!count++){
            stream.open(std::filesystem::path(folder)/L"moving-mount.tsv",std::ios::binary);
            stream<<"coreFrame\tpreviousFrame\tpreviousQpc\tqpc\tfrequency\tsample\tstatus"
                    "\tcandidate\tsameSeat\tmountQpc\tconsumeQpc\tb4EndQpc\tb5EndQpc\tgeneration"
                    "\tticket\tsubmission\tsameEye\townerKnown\thypothesisOnly\tgap"
                    "\tpx\tpy\tpz\trx\try\trz\tux\tuy\tuz\tfx\tfy\tfz"
                    "\tpanX\tpanY\tpanZ\tneckX\tneckY\tneckZ\theadX\theadY\theadZ"
                    "\tleftX\tleftY\tleftZ\trightX\trightY\trightZ\n";
        }
        char buf[1536];char* at=buf;
        auto add=[&](auto value){
            if(at!=buf)*at++='\t';
            at=std::to_chars(at,buf+sizeof(buf),value).ptr;
        };
        add(w.frame);add(w.previousFrame);add(w.previous);add(w.present);add(w.hz);add(sample);
        *at++='\t';for(char c:std::string_view(r.status))*at++=c;
        add(unsigned(r.candidate));add(unsigned(r.sameSeat));add(s.mountReady);
        add(r.overlay?r.overlay->consume:0);add(a.timing.b4End);add(a.timing.b5End);
        add(a.generation);add(a.ticket);add(a.submission.serial);add(unsigned(r.sameEye));
        add(unsigned(movingmount::Overlay::ownerKnown));add(unsigned(movingmount::Overlay::hypothesisOnly));
        if(r.overlay){
            auto& o=*r.overlay;
            add(o.gap);
            for(auto v:{o.eye.position,o.eye.right,o.eye.up,o.eye.forward,o.pan,o.neck,o.head,o.left,o.right}){
                add(v.x);add(v.y);add(v.z);
            }
        }else for(unsigned j=0;j<28;++j)*at++='\t';
        *at++='\n';
        stream.write(buf,at-buf).flush();failed=!stream;
    }catch(...){failed=true;}
}
} // namespace ac6::movingtrace
