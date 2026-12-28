#pragma once
#include "stereo.hpp"
#include "scene_audit.hpp"
#include <filesystem>
#include <fstream>
#include "view_timing.hpp"
#include <atomic>
#include <charconv>
#include <cstdint>

// Read-only AC TEST observations. Never publish a camera, identity or XR view.
namespace ac6::viewproof {
inline std::atomic<bool> enabled{};
struct Optical {
    Camera pose{};
    float fov{};
    bool valid()const noexcept {return pose.usable() && fov>.1f && fov<3.14f;}
};
// The snapshot is copied only after the existing calibration write succeeded.
// consume() and take() are protected by camera.cpp's existing lock.
struct Originals {
    Optical pending{},closed{};
    uint64_t id{};
    void seal(uint64_t serial) noexcept {closed=pending;pending={};id=serial;}
    Optical take(uint64_t serial) noexcept {
        const auto value=serial && id==serial?closed:Optical{};
        closed={};id=0;return value;
    }
};
struct Draw {
    int64_t bind{},begin{},end{};
    // Optical fit and reflected AC TEST constants only. No bytecode or resource.
    Camera axes{};
    float sx{},sy{},ox{},oy{};
    sceneaudit::Report audit{};
    unsigned mode{}; // 0 unavailable, 1 inverse check, 2 camera-relative hypothesis
    void observe(const std::array<float,16>& vp,bool checked,const std::optional<Vec>& relative) noexcept {
        mode=0;
        if(checked==relative.has_value())return;
        for(float v:vp)if(!std::isfinite(v))return;
        auto row=[&](unsigned i){return Vec{vp[i],vp[i+1],vp[i+2]};};
        auto z=row(12);
        const float len=std::sqrt(dot(z,z));
        if(std::abs(len-1.f)>.001f)return;
        z=scale(z,1.f/len);
        auto x=scale(row(0),1.f/len),y=scale(row(4),1.f/len);
        ox=dot(x,z);oy=dot(y,z);
        x=minus(x,scale(z,ox));y=minus(y,scale(z,oy));
        sx=std::sqrt(dot(x,x));sy=std::sqrt(dot(y,y));
        if(!(sx>.1f && sy>.1f && sx<100 && sy<100 && std::abs(ox)<1 && std::abs(oy)<1))return;
        x=scale(x,1.f/sx);y=scale(y,1.f/sy);
        if(std::abs(dot(x,y))>.0002f || std::abs(dot(x,z))>.0002f ||
           std::abs(dot(y,z))>.0002f || dot(cross(x,y),z)<.999f)return;
        // Solve clip.x=clip.y=clip.w=0. Relative VP may omit translation;
        // accept its explicit origin only with the dedicated relative check.
        const float dz=-vp[15]/len;
        Vec center=plus(plus(scale(x,(-vp[3]/len-ox*dz)/sx),
                             scale(y,(-vp[7]/len-oy*dz)/sy)),scale(z,dz));
        if(relative){
            if(dot(center,center)>1.e-6f)return;
            center=*relative;
        }
        axes={x,y,z,center};
        if(axes.usable())mode=checked?1u:2u;
    }
};
struct Submitted {
    uint64_t frame{},generation{},ticket{},serial{};
    int64_t submit{};
    Draw draw;
};
// recordActors and recordViewTiming both run on the accepting Present thread.
// Never join by the last seen pose, even if a callback changed threads.
inline thread_local Submitted receipt;
// A solo b8 sample has no trainer evidence. Keep it separate from seat-views.
inline thread_local Submitted soloScene;
template<class Row>
inline void accept(const Row* rows,size_t count) noexcept {
    receipt={};soloScene={};
    for(size_t i=0;i<count;++i){
        const auto& r=rows[i];
        if(r.model!=8070)continue;
        if(receipt.frame || soloScene.frame || !r.valid()){receipt={};soloScene={};return;}
        auto& dest=r.paired?receipt:soloScene;
        dest={r.frame,r.generation,r.ticket,r.submit.serial,r.submit.qpc,r.reads.scene};
    }
}
inline Submitted take(uint64_t frame) noexcept {
    auto value=frame && receipt.frame==frame?receipt:Submitted{};
    receipt={};return value;
}
inline bool ordered(const viewtiming::Row& row,const Submitted& scene) noexcept {
    auto& d=scene.draw;
    return row.interval() && row.receipt() && scene.frame==row.frame && scene.generation && scene.ticket &&
        scene.serial && row.sample.begin<=d.bind && d.bind<=d.begin && d.begin<=d.end &&
        d.end<=scene.submit && scene.submit<=row.present;
}

// Present-only sidecar. A rigid inverse on its own is an observation,
// not permission to classify a VP, owner, or renderer camera.
inline std::ofstream sceneStream;
// Same Present thread, frame bound and flush cadence as scene-audit.tsv.
// Native little endian: AC6VP01\0, then 14 uint64_t + 92 binary32 per record.
// No new map, and no input back into the optical fit or renderer.
inline std::ofstream vpStream;
inline void saveVp(const std::wstring& dir,const viewtiming::Row& row,uint64_t source,
                   const Submitted& scene) noexcept {
    const auto& d=scene.draw;
    const auto& p=d.audit;
    if(!ordered(row,scene) || p.stage!=sceneaudit::sampled || p.extended!=2 ||
       p.finite!=7 || !p.orientation)return;
    static bool attempted=false;
    try{
        if(!attempted){
            attempted=true;
            vpStream.open(std::filesystem::path(dir)/L"scene-vp.bin",std::ios::binary);
            vpStream.write("AC6VP01",8);
        }
        if(!vpStream)return;
        const auto& i=row.sample;
        const uint64_t ids[]={row.frame,uint64_t(row.present),uint64_t(row.frequency),i.id,
            source,uint64_t(i.writes.firstQpc),uint64_t(i.reads.firstQpc),scene.generation,
            scene.ticket,scene.serial,uint64_t(d.bind),uint64_t(d.begin),uint64_t(d.end),uint64_t(scene.submit)};
        static_assert(sizeof(ids)==112 && sizeof(p.constants)==368);
        vpStream.write(reinterpret_cast<const char*>(ids),sizeof(ids));
        vpStream.write(reinterpret_cast<const char*>(&p.constants),sizeof(p.constants));
    }catch(...){}
}
inline void auditScene(const std::wstring& dir,const viewtiming::Row& row,uint64_t source,
                       const Submitted& scene) noexcept {
    if(!row.interval() || !row.frame || dir.empty())return;
    auto& out=sceneStream;
    static bool opened=false;
    static size_t count=0;
    try{
        if(!opened){
            opened=true;
            out.open(std::filesystem::path(dir)/L"scene-audit.tsv",std::ios::binary);
            out<<"coreFrame\tqpc\tsource\twriteQpc\treadQpc\tunmatched\tnullWrites\totherWrites"
                  "\tgeneration\tticket\tsubmission\tbindQpc\tbeginQpc\tendQpc\tsubmitQpc\tordered"
                  "\tmode\tstage\textended\tfinite\tperspective\taffine\tlens\tcompatible\trigid"
                  "\tviewInverse\trotationOnly\tprojectionInverse\tvpInverse\torientation\tclipSign"
                  "\tfocalY\tbasis0\tbasis1\ttranslation0\ttranslation1\tinversePose\n";
            out.precision(9);
        }
        if(!out || ++count>65536)return;
        const auto& i=row.sample;
        const auto& d=scene.draw;
        const auto& p=d.audit;
        out<<row.frame;
        auto field=[&](auto v){out<<'\t'<<v;};
        field(row.present);field(source);field(i.writes.firstQpc);field(i.reads.firstQpc);
        field(i.unmatched);field(i.nullWrites);field(i.unmatched-i.nullWrites);
        field(scene.generation);field(scene.ticket);field(scene.serial);
        field(d.bind);field(d.begin);field(d.end);field(scene.submit);field(unsigned(ordered(row,scene)));
        field(d.mode);field(p.stage);field(p.extended);field(p.finite);
        field(p.perspective);field(p.affine);field(p.lens);field(p.compatible);field(p.rigid);
        field(p.viewInverse);field(p.rotationOnly);field(p.projectionInverse);field(p.vpInverse);
        field(p.orientation);field(p.clipSign);field(p.focalY);field(p.basis[0]);field(p.basis[1]);
        field(p.translation[0]);field(p.translation[1]);
        out<<'\t';
        if(p.orientation && p.pose.usable() && ordered(row,scene)){
            char sep=0;
            for(Vec v:{p.pose.right,p.pose.up,p.pose.forward,p.pose.position}){
                if(sep)out<<sep;
                out<<v.x<<','<<v.y<<','<<v.z;
                sep=',';
            }
        }
        out<<'\n';
        if(out)saveVp(dir,row,source,scene);
        if(count%64==0){
            out.flush();
            if(vpStream.is_open())vpStream.flush();
        }
    }catch(...){}
}

class Writer {
    // Present only. Never block an existing camera callback for file IO.
    std::wstring path;
    char buffer[32768]{};
    size_t used{};
    uint64_t previous{};
    int64_t previousQpc{},lastFlush{};
    bool created{},failed{};
public:
    static constexpr char header[]="coreFrame\tqpc\tfrequency\tintervalId\tsource\tsourceQpc"
        "\twriteQpc\treadQpc\tflat\tclean\toriginal\treadback\tgeneration\tticket\tsubmission"
        "\tbindQpc\tbeginQpc\tendQpc\tsubmitQpc\tordered\tmode\tdraw\tlens\n";
    bool flush() noexcept {
        if(sceneStream.is_open())sceneStream.flush();
        if(vpStream.is_open())vpStream.flush();
        if(failed || !used)return !failed;
        auto file=_wfsopen(path.c_str(),created?L"ab":L"wbx",_SH_DENYWR);
        if(!file){failed=true;return false;}
        bool ok=std::fwrite(buffer,1,used,file)==used;
        ok=std::fclose(file)==0 && ok;
        created=true;used=0;lastFlush=previousQpc;failed=!ok;
        return ok;
    }
    void gap() noexcept {previous=0;previousQpc=0;receipt={};soloScene={};}
    bool append(const std::wstring& dir,const viewtiming::Row& row,uint64_t source,Optical original,
                Optical read,const Submitted& result,bool nativeComparison=false) noexcept {
        const auto srcQpc=source && source==previous && source+1==row.frame?previousQpc:0;
        if(!row.frame || row.frame<=previous || row.present<=previousQpc || row.frequency<=0){
            gap();return false;
        }
        previous=row.frame;previousQpc=row.present;
        const bool single=!result.frame && soloScene.frame==row.frame;
        auditScene(dir,row,source,single?soloScene:result);
        soloScene={};
        if(!source && !nativeComparison)return true;
        if(failed || dir.empty())return false;
        if(path.empty()){
            try{path=dir+((dir.back()==L'\\'||dir.back()==L'/')?L"":L"\\")+L"seat-views.tsv";}
            catch(...){failed=true;return false;}
            std::memcpy(buffer,header,sizeof(header)-1);
            used=sizeof(header)-1;lastFlush=row.present;
        }
        if(path.compare(0,dir.size(),dir)!=0 ||
           path.size()!=dir.size()+(dir.back()!=L'\\'&&dir.back()!=L'/')+sizeof("seat-views.tsv")-1){
            failed=true;return false;
        }
        // An observed native comparison has zero calibration writes. Emit
        // just the schema for the offline clock join, never a seat receipt.
        if(!source)return true;
        // At most 60 scalar fields, each bounded to 32 ASCII characters.
        if(sizeof(buffer)-used<2048 && !flush())return false;
        char* p=buffer+used;
        auto put=[&](auto v,char end='\t'){p=std::to_chars(p,p+32,v).ptr;*p++=end;};
        auto pose=[&](const Camera& c){
            for(Vec v:{c.right,c.up,c.forward,c.position}){
                put(v.x,',');put(v.y,',');put(v.z,',');
            }
        };
        auto optics=[&](const Optical& o,bool allowed){
            if(allowed && o.valid()){pose(o.pose);put(o.fov);}else *p++='\t';
        };
        const auto& interval=row.sample;
        put(row.frame);put(row.present);put(row.frequency);put(interval.id);
        put(source);put(srcQpc);put(interval.writes.firstQpc);put(interval.reads.firstQpc);
        put(unsigned(row.flat));put(unsigned(row.clean()));
        const bool once=row.interval() && row.flat && interval.reads.count==1 && interval.writes.count==1 &&
                        !interval.switches && interval.last<row.present && srcQpc>0;
        optics(original,once);optics(read,once);
        const auto& d=result.draw;
        put(result.generation);put(result.ticket);put(result.serial);put(d.bind);put(d.begin);put(d.end);
        put(result.submit);put(unsigned(ordered(row,result)));put(d.mode);
        if(d.mode){
            pose(d.axes);p[-1]='\t';put(d.sx,',');put(d.sy,',');put(d.ox,',');put(d.oy);
        }else{*p++='\t';*p++='\t';}
        p[-1]='\n';used=size_t(p-buffer);
        return row.present-lastFlush<row.frequency || flush();
    }
};
} // namespace ac6::viewproof
