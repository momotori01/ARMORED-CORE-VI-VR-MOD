#pragma once
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <share.h>
#include <string>

// Diagnostic only. No pose, XR time, ownership or simulation ticket is returned.
namespace ac6::viewtiming {
struct Visits {
    uint64_t count{},firstOrder{},lastOrder{};
    int64_t firstQpc{},lastQpc{};
    void add(uint64_t order,int64_t stamp) noexcept {
        if(!count){firstOrder=order;firstQpc=stamp;}
        ++count;lastOrder=order;lastQpc=stamp;
    }
};
struct Interval {
    uint64_t frame{},id{},events{},switches{},unmatched{};
    int64_t begin{},end{},last{};
    Visits reads,writes;
    bool invalid{};
    uint64_t nullWrites{};
    void tick(int64_t qpc) noexcept {
        if(qpc<=0 || qpc<last) invalid=true;
        last=qpc;
    }
    void read(int64_t qpc,bool changed) noexcept {
        tick(qpc);switches+=changed;reads.add(++events,qpc);
    }
    void write(int64_t qpc,bool matched,bool nonNull=true) noexcept {
        tick(qpc);++events;
        if(!matched && !nonNull)++nullWrites;
        if(matched) writes.add(events,qpc);
        else ++unmatched;
    }
};

// All calls serialized by the camera lock. consume() closes an interval and
// immediately starts the next one, including callbacks during trainingPose().
class Capture {
    Interval open{},closed{};
    uint64_t serial{};
    void start(uint64_t frame,int64_t qpc) noexcept {
        open={};open.frame=frame;open.begin=qpc;open.tick(qpc);
    }
public:
    uint64_t frame()const noexcept{return open.frame;}
    bool armed()const noexcept{return open.frame!=0;}
    void stop() noexcept {open={};closed={};}
    void read(int64_t qpc,bool changed) noexcept {if(armed()) open.read(qpc,changed);}
    void write(int64_t qpc,bool matched,bool nonNull=true) noexcept {if(armed()) open.write(qpc,matched,nonNull);}
    uint64_t consume(int64_t qpc) noexcept {
        if(!armed()) return 0;
        closed=open;
        // consume() is after Present's timestamp. Keep last at the final
        // callback so clean() can reject events at or after Present.
        if(qpc<=0 || qpc<closed.last) closed.invalid=true;
        closed.end=qpc;
        if(++serial==0) ++serial;
        closed.id=serial;
        start(closed.frame+1,qpc);
        return serial;
    }
    Interval take(uint64_t frame,uint64_t id,int64_t armQpc) noexcept {
        if(!frame || frame==UINT64_MAX || armQpc<=0){stop();return {};}
        const bool match=id && id==closed.id && frame==closed.frame;
        const Interval result=match?closed:Interval{};
        closed={};
        if(!match || open.frame!=frame+1) start(frame+1,armQpc);
        return result;
    }
};

struct Row {
    uint64_t frame{},candidate{};
    int64_t present{},poseBegin{},poseEnd{},frequency{};
    unsigned reads{},writes{};
    bool flat{};
    Interval sample{};
    bool interval()const noexcept {
        return sample.id && sample.frame==frame && !sample.invalid && sample.begin>0 &&
            sample.begin<=present && present<=sample.end && frequency>0;
    }
    bool clean()const noexcept {
        return interval() && flat && reads==1 && writes==1 &&
            sample.reads.count==1 && sample.writes.count==1 &&
            !sample.switches && !sample.unmatched && sample.last<present;
    }
    bool receipt()const noexcept {
        return interval() && candidate==frame && poseBegin>=sample.end && poseEnd>=poseBegin;
    }
    const char* order()const noexcept {
        if(!sample.id) return "gap";
        if(sample.unmatched || sample.switches) return "ambiguous";
        if(sample.reads.count>1 || sample.writes.count>1) return "multiple";
        if(!sample.reads.count || !sample.writes.count) return "missing";
        return sample.reads.firstOrder<sample.writes.firstOrder?"read-write":"write-read";
    }
};

// Present thread only. Do not allocate, format, log or perform IO on a camera hook.
class Writer {
    std::wstring path;
    char bytes[65536]{};
    size_t used{};
    uint64_t frame{};
    int64_t qpc{},flushed{};
    bool created{},failed{};
public:
    static constexpr char header[]=
        "coreFrame\tqpc\tfrequency\tintervalId\tbeginQpc\tconsumeQpc\tposeBeginQpc\tposeEndQpc"
        "\tcandidateFrame\treads\twrites\tobservedReads\tobservedWrites\tswitches\tunmatchedWrites"
        "\treadQpc\twriteQpc\tlastReadQpc\tlastWriteQpc\treadOrder\twriteOrder\tlastReadOrder"
        "\tlastWriteOrder\torder\tflatValid\tintervalValid\tclean\tcandidateSameFrame\n";
    bool flush() noexcept {
        if(failed || !used) return !failed;
        FILE* fp=_wfsopen(path.c_str(),created?L"ab":L"wbx",_SH_DENYWR);
        if(!fp){failed=true;return false;}
        bool ok=std::fwrite(bytes,1,used,fp)==used;
        failed=std::fclose(fp)!=0 || !ok;
        created=true;used=0;flushed=qpc;
        return !failed;
    }
    bool append(const std::wstring& folder,const Row& r) noexcept {
        if(failed || folder.empty() || !r.frame || r.frame<=frame ||
           r.present<=qpc || r.frequency<=0) return false;
        const bool separator=folder.back()!=L'\\' && folder.back()!=L'/';
        if(path.empty()){
            try{path=folder+(separator?L"\\view-timing.tsv":L"view-timing.tsv");}
            catch(...){failed=true;return false;}
            used=sizeof(header)-1;std::memcpy(bytes,header,used);flushed=r.present;
        }else if(path.size()!=folder.size()+separator+sizeof("view-timing.tsv")-1 ||
                 path.compare(0,folder.size(),folder)!=0) return false;
        if(sizeof(bytes)-used<1024 && !flush()) return false;
        // 27 counters of at most 20 digits, order label, tabs and newline.
        char* p=bytes+used;
        auto put=[&](auto v){p=std::to_chars(p,bytes+sizeof(bytes),v).ptr;*p++='\t';};
        const auto& s=r.sample;
        put(r.frame);put(r.present);put(r.frequency);put(s.id);put(s.begin);put(s.end);
        put(r.poseBegin);put(r.poseEnd);put(r.candidate);put(s.reads.count);put(s.writes.count);
        put(r.reads);put(r.writes);put(s.switches);put(s.unmatched);
        put(s.reads.firstQpc);put(s.writes.firstQpc);put(s.reads.lastQpc);put(s.writes.lastQpc);
        put(s.reads.firstOrder);put(s.writes.firstOrder);put(s.reads.lastOrder);put(s.writes.lastOrder);
        for(auto a=r.order();*a;++a) *p++=*a;
        *p++='\t';put(unsigned(r.flat));put(unsigned(r.interval()));put(unsigned(r.clean()));put(unsigned(r.receipt()));
        p[-1]='\n';used=size_t(p-bytes);frame=r.frame;qpc=r.present;
        return qpc-flushed<r.frequency || flush();
    }
};
} // namespace ac6::viewtiming
