#pragma once
#include "camera.hpp"
#include <charconv>
#include <cstdio>
#include <share.h>
#include <string>

// Present thread only. Caller gates on acTestManual, garage detection and
// inspect::foreground(hwnd). Same frame/ms origin as menu-input.tsv.
namespace ac6::manualcamera {
struct Recorder {
    static constexpr uint64_t durationMs=300000;
    uint64_t endMs=durationMs;
    static constexpr char header[]=
        "frame\tms\tqpc\tcoreFrame\tvalid\treads\twrites\tpx\tpy\tpz\trx\try\trz\tux\tuy\tuz\tfx\tfy\tfz\tverticalRad\n";
    std::wstring path;
    char buffer[65536]{};
    size_t used{};
    uint64_t lastWrite{};
    bool created{},failed{};

    bool flush() noexcept {
        if(failed || !used) return !failed;
        // Allow a live reviewer to read completed rows between writes.
        FILE* file=_wfsopen(path.c_str(),created?L"ab":L"wbx",_SH_DENYWR);
        if(!file){
            failed=true;
            return false;
        }
        const bool written=std::fwrite(buffer,1,used,file)==used;
        failed=std::fclose(file)!=0 || !written;
        used=0;
        created=true;
        return !failed;
    }
    bool record(const std::wstring& folder,unsigned frame,uint64_t ms,const Observed& o,
                int64_t qpc=0,unsigned coreFrame=0) noexcept {
        if(failed || folder.empty()) return false;
        if(ms>=endMs) return flush();
        if(path.empty()){
            try { path=folder+L"manual-camera.tsv"; }
            catch(...){failed=true;return false;}
            for(char c:header) if(c) buffer[used++]=c;
        }
        // At most 20 fields of <= 20 characters, separators included in reserve.
        if(sizeof(buffer)-used<512 && !flush()) return false;
        char* p=buffer+used;
        auto field=[&](auto value){
            p=std::to_chars(p,buffer+sizeof(buffer),value).ptr;
            *p++='\t';
        };
        const bool valid=o.reads==1 && o.writes==1 && !o.drawn && o.base.usable() &&
                         o.fov>.1f && o.fov<3.14f;
        field(frame);field(ms);field(qpc);field(coreFrame);
        field(unsigned(valid));field(o.reads);field(o.writes);
        if(valid){
            for(Vec v:{o.base.position,o.base.right,o.base.up,o.base.forward}){
                field(v.x);field(v.y);field(v.z);
            }
            field(o.fov);
        }else{
            // Preserve missing frames without inventing a neutral pose.
            for(unsigned i=0;i<13;++i) *p++='\t';
        }
        p[-1]='\n';
        used=size_t(p-buffer);
        if(ms-lastWrite<1000) return true;
        lastWrite=ms;
        return flush();
    }
};
inline Recorder trace;
inline bool record(const std::wstring& folder,unsigned frame,uint64_t elapsedMs,const Observed& obs,
                   int64_t qpc=0,unsigned coreFrame=0) noexcept {
    return trace.record(folder,frame,elapsedMs,obs,qpc,coreFrame);
}
inline bool flush() noexcept {return trace.flush();}
} // namespace ac6::manualcamera
