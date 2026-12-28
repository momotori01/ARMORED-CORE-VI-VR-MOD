#pragma once
#include <cstdint>
namespace huddelta {
// No release on rejection alone. The host owns the one-shot until the last
// list recording is reset/destroyed and every relevant queue is fenced.
struct Retirement {
    using Token=uint64_t;
    Token recording{},queue{};
    unsigned executions{};
    bool retired{},foreign{},discard{},signaled{},signalFailed{},safe{};
    bool record(Token id,Token q){
        if(!id || !q || recording)return false;
        recording=id;queue=q;return true;
    }
    bool notify(Token id,Token q){
        if(!recording || id!=recording)return false;
        if(q!=queue || retired)foreign=true;
        if(++executions!=1 || foreign)discard=true;
        return !discard;
    }
    void reset(Token id){if(recording && id==recording)retired=true;}
    void cancel(){discard=true;}
    enum Action{hold,signal,poll,release,quarantine};
    Action next()const{
        if(safe || !recording)return release;
        if(!retired)return hold;
        if(foreign || signalFailed)return quarantine;
        // A missing submission callback isn't proof of non-execution.
        // Even cancellation before Execute takes a fence after retirement.
        return signaled?poll:signal;
    }
    void queued(bool success){
        if(success)signaled=true;
        else signalFailed=discard=true;
    }
    void completed(uint64_t value){
        if(next()!=poll || !value)return;
        if(value==1)safe=true;
        else signalFailed=discard=true; // Includes UINT64_MAX (device removal).
    }
    // Only an independently verified all-queue drain or removed device.
    bool externallyDrained(){
        if(recording && !retired)return false;
        safe=discard=true;return true;
    }
};
} // namespace huddelta
