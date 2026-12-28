#pragma once
#include "training_view.hpp"
#include <filesystem>
#include <fstream>

// AC TEST moving seat only. Retrospective comparison, never a camera provider.
// The original command may still be rejected by take(), so the independent
// seat-views receipt is required before counting any actual writes.
namespace ac6::seatshadow {
struct Frame {
    uint64_t frame{},generation{},ticket{},serial{};
    int64_t b4{},submit{};
    Camera rigid{};
    bool verified{},sameRefs{};
};
struct Write {
    uint64_t source{};
    Camera offered{};
};
inline Write observe(const trainingview::Command* cmd) noexcept {
    if(!cmd || !cmd->issued || !cmd->movingUntil || cmd->mountUntil)return {};
    return {cmd->sourceFrame,cmd->seat};
}
inline double yaw(const Camera& c) noexcept {
    return std::atan2(double(c.forward.x),-double(c.forward.z))*57.29577951308232;
}
struct Delta {double m{},deg{};};
inline Delta gap(const Camera& a,const Camera& b) noexcept {
    const auto d=minus(a.position,b.position);
    return {std::sqrt(double(dot(d,d))),std::abs(std::remainder(yaw(a)-yaw(b),360.))};
}
enum Flag : unsigned {
    badCommand=1, badPrevious=2, missingCopy=4, differentUpload=8, stale=16,
    invalidPose=32, unconfirmedSelector=64, abrupt=128
};
struct Evidence {
    unsigned flags{};
    Delta correction{},rawStep{},oldStep{};
    bool raw{},hasStep{},wasRaw{};
};
class History {
    Frame previous{};
    Write prior{};
    bool lastRaw{};
public:
    Evidence compare(Frame now,Write seen,unsigned visits,int64_t write,int64_t ready,
                     int64_t hz,bool equal) noexcept {
        using namespace trainingview;
        Evidence r{};
        const auto& old=seen.offered;
        const bool consecutive=now.frame>1 && previous.frame==now.frame-1;
        if(!seen.source || !consecutive || seen.source!=previous.frame || visits!=1 ||
           !groundSeat(old))r.flags|=badCommand;
        if(!previous.verified || !previous.generation || !previous.ticket || !previous.serial ||
           !matches(old,previous.rigid) || !closeTo(old.right,previous.rigid.right,.0001f))
            r.flags|=badPrevious;
        if(!equal || !now.verified || !ready)r.flags|=missingCopy;
        if(now.generation!=previous.generation || now.ticket!=previous.ticket ||
           !now.serial || now.serial<=previous.serial)r.flags|=differentUpload;
        if(!(hz>0 && now.b4>0 && now.b4<=now.submit && now.submit<=ready && ready<write &&
             double(write-now.b4)*1000<=double(hz)*8))r.flags|=stale;
        if(!groundSeat(now.rigid))r.flags|=invalidPose;
        // "raw" reproduces the unrestricted one-frame substitution for
        // analysis only. Do not mistake this for authority to apply it.
        r.raw=!r.flags;
        if(!now.sameRefs)r.flags|=unconfirmedSelector;
        if(r.raw){
            r.correction=gap(now.rigid,old);
            if(r.correction.m>.025 || r.correction.deg>1)r.flags|=abrupt;
        }
        if(consecutive && prior.source && prior.source==now.frame-2 && groundSeat(prior.offered) &&
           !(r.flags&badCommand)){
            r.wasRaw=lastRaw;
            r.hasStep=true;
            r.oldStep=gap(old,prior.offered);
            r.rawStep=gap(r.raw?now.rigid:old,lastRaw?previous.rigid:prior.offered);
        }
        previous=now;
        prior=(r.flags&badCommand)?Write{}:seen;
        lastRaw=r.raw;
        return r;
    }
};
// Present only, outside the camera and collector locks. No addresses, raw CBV,
// trainer poses or predicted transforms. Reject late writes during offline join.
inline void record(const std::wstring& folder,Frame now,Write seen,unsigned visits,
                   int64_t write,int64_t ready,int64_t hz,bool equal) noexcept {
    static History history;
    const auto r=history.compare(now,seen,visits,write,ready,hz,equal);
    if(!seen.source)return;
    try{
        static std::ofstream out;
        static unsigned records{};
        if(records>=2048)return;
        if(!records++){
            out.open(std::filesystem::path(folder)/L"seat-shadow.tsv",std::ios::binary);
            out.precision(10);
            out<<"coreFrame\tsource\twriteQpc\treadyQpc\tb4EndQpc\tsubmitQpc\tgeneration\tticket\tsubmission"
                "\tflags\traw\tstep\tpreviousRaw\toldX\toldY\toldZ\toldYaw"
                "\tnewX\tnewY\tnewZ\tnewYaw\tdeltaM\tdeltaDeg\toldStepM\toldStepDeg\trawStepM\trawStepDeg\n";
        }
        if(!out)return;
        out<<now.frame;
        auto f=[&](auto v){out<<'\t'<<v;};
        f(seen.source);f(write);f(ready);f(now.b4);f(now.submit);f(now.generation);
        f(now.ticket);f(now.serial);f(r.flags);f(r.raw);f(r.hasStep);f(r.wasRaw);
        auto pose=[&](Camera c){f(c.position.x);f(c.position.y);f(c.position.z);f(yaw(c));};
        if(trainingview::groundSeat(seen.offered))pose(seen.offered);else out<<"\t\t\t\t";
        if(r.raw){pose(now.rigid);f(r.correction.m);f(r.correction.deg);}
        else out<<"\t\t\t\t\t\t";
        if(r.hasStep){f(r.oldStep.m);f(r.oldStep.deg);f(r.rawStep.m);f(r.rawStep.deg);}
        else out<<"\t\t\t\t";
        out<<'\n';
        out.flush();
    }catch(...){}
}
} // namespace ac6::seatshadow
