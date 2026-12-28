#pragma once
#include <cstdint>

namespace ac6 {
// One diagnostic per recording. This policy is metadata only. It neither
// registers draw callbacks nor schedules any readback or input.
class CoopGarageObservation {
public:
    using Id=std::uint64_t;
    struct Context {
        Id generation{},queue{},swapchain{},frequency{};
        unsigned width{},height{},format{};
        bool operator==(const Context&) const=default;
    };
    struct Frame {
        Context context{};
        Id core{},present{},qpc{},back{};
        bool operationRoot{},foreground{},stopped{},conflict{};
    };
    struct Trace {
        Frame origin;
        unsigned rows{},dropped{},overwritten{};
        bool finalChain{},separatePlane{};
    };
    enum class Result { Rejected, CommandsOnly, Isolated };
    // Call on an already scheduled CAPTURE accepted after image #1. An
    // external controller may keep a bounded rolling, metadata-only stream.
    bool arm(bool enabled,bool captureOnly,unsigned image,const Frame& f) {
        const auto& c=f.context;
        if(once || !enabled || !captureOnly || image!=1 || !safe(f) ||
           !c.generation || !c.queue || !c.swapchain || !c.frequency ||
           c.width!=1920 || c.height!=1080 || !c.format) return false;
        once=armed=true;
        initial=last=f;
        return true;
    }
    // Every subsequent Present, including the one that actually queued PPM.
    // An actual stop or focus loss permanently retires this sample.
    bool observe(const Frame& f,unsigned queuedImage) {
        if(!armed) return false;
        if(!safe(f) || f.context!=initial.context || f.core<=last.core ||
           f.present!=last.present+1 || f.qpc<=last.qpc ||
           (f.qpc-initial.qpc)/f.context.frequency>=5 || (queuedImage && queuedImage!=2)) {
            armed=false;
            return false;
        }
        last=f;
        if(!queuedImage) return false;
        armed=false;
        queued=true;
        return true;
    }
    Result finish(const Trace& trace,const Frame& publishedOrigin,unsigned ticket,
                  bool completed,bool pairConfirmed) {
        if(!queued) return Result::Rejected;
        queued=false;
        auto matches=[&](const Frame& f){
            return safe(f) && last.context==f.context && last.core==f.core &&
                   last.present==f.present && last.back==f.back && last.qpc==f.qpc;
        };
        if(!completed || !pairConfirmed || ticket!=2 || !matches(publishedOrigin) ||
           !matches(trace.origin) || !trace.rows || trace.rows>1024 ||
           trace.dropped || trace.overwritten || !trace.finalChain) return Result::Rejected;
        return trace.separatePlane ? Result::Isolated : Result::CommandsOnly;
    }
private:
    Frame initial{},last{};
    bool once{},armed{},queued{};
    static bool safe(const Frame& f) {
        return f.core && f.present && f.qpc && f.back && f.operationRoot &&
               f.foreground && !f.stopped && !f.conflict;
    }
};
} // namespace ac6
