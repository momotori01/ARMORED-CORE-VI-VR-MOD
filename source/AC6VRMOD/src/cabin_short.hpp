#pragma once
// One pixel shader draws everything of the cabin: the panels, the pilot and the monitor, in the dark before the start,
// while the AC runs and when it is down. A pixel of the pilot reads seven pictures of the panels for nothing, and all of
// them carry what belongs to the other hours. So the same text is compiled three times more with the hour (the AC runs)
// and the thing written in: 14011 instructions become 613 for the pilot, 1651 for the monitor and 5580 for the panels.
// The rules stay in one place, and the picture is the same.
//
// And three more for the dark cabin before the start, with only the emergency lamp (night_lamp.hpp) on: it is where the wearer
// sits longest without a fight, and the whole shader made its panels cost three times what they do with the power on.
//
// The compiler runs on a thread of its own. Until it is done, and whenever the AC does not run, the whole shader draws.
//
//   AC6VR_CABIN_SHORT=0   the whole shader for everything, to compare. 1 the pilot, 2 the monitor, 4 the panels while the AC
//                         runs, 8, 16 and 32 the same three before the start, or a sum. 31 in the game: 32 loses the device with WARP
//
// The shader of the panels leaves holes, so the depth is settled only behind it, and it runs for much that is covered in the
// end: 1.3 to 1.5 times as often as with the depth there already. So that is drawn before (first()), with the same holes and
// nothing else, and then the shader for what is seen.
//
//   AC6VR_CABIN_FIRST=0   the panels without that, to compare
//
// The tests draw with the whole one unless they ask, for each of them would compile these behind its back. When the shaders
// for the package are made (AC6VR_SHADER_PACK), they are made at once and drawn with.
#include "log.h"
#include "shader_cache.hpp"
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>

namespace ac6 {
class CabinShort {
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
public:
    enum Kind : unsigned { suit,monitor,shell,things,kinds=2*things };   // `things` further on: the same before the start
    static unsigned wanted(){
        wchar_t v[4]{};
        const auto n=GetEnvironmentVariableW(L"AC6VR_CABIN_SHORT",v,4);
        if(n==1 && v[0]>=L'0' && v[0]<=L'9') return unsigned(v[0]-L'0');
        if(n==2 && v[0]>=L'1' && v[0]<=L'6' && v[1]>=L'0' && v[1]<=L'9') return (unsigned(v[0]-L'0')*10+unsigned(v[1]-L'0'))&63u;
#ifdef AC6VR_SIMULATED_XR
        return packing()?63u:0u;
#else
        return 31u;     // without the panels in the dark, until it is known why WARP loses the device with them (12-25)
#endif
    }
    // The hour as draw() tells it to the shader: power.x, .z and .w, and forwardAxis.w.
    static bool runs(const float* view){return view[48]==1 && view[50]==0 && view[51]==1 && view[11]<1.5f;}
    // Before the start: no power, nothing of the outside, and the emergency lamp on (the caller knows).
    static bool sleeps(const float* view){return view[48]==0 && view[50]==0 && view[51]==0 && view[11]>=0 && view[11]<.5f;}
    // `whole` with that written in. Empty when it is not the text this was made for: then the whole one stays.
    static std::string text(const std::string& whole,Kind which){
        const bool dark=which>=things;const auto kind=Kind(which%things);
        static constexpr char start[]="float4 ps(Varying v):SV_Target{";
        const auto at=whole.find(start);
        if(at==std::string::npos || whole.find(start,at+1)!=std::string::npos) return {};
        std::string tail=whole.substr(at+sizeof(start)-1);
        const auto swap=[&](const char* from,const char* to){
            const std::string a=from,b=to;
            size_t n=0;
            for(size_t i=tail.find(a);i!=std::string::npos;i=tail.find(a,i+b.size()),++n) tail.replace(i,a.size(),b);
            return n;
        };
        const char* const power=dark?"0.0":"1.0";
        if(!swap("forwardAxis.w>1.5","false") || !swap("forwardAxis.w<1.5","true") || !swap("power.x",power) || !swap("power.w",power) ||
           !swap("power.z","0.0")) return {};
        if(dark && (!swap("forwardAxis.w<.5","true") || !swap("forwardAxis.w>.5","false") || !swap("cabin[0].w>0","true"))) return {};
        const char* first="\n";
        if(kind==suit){
            if(swap("v.part-36)","slice)")!=1) return {};
            first="\n    const uint slice=v.part-36u;v.part=37u;\n";
        }
        else if(kind==monitor) first="\n    v.part=25u;\n";
        else if(swap("if(v.part==25){","if(false){")!=1 || !swap("v.part>=36 && v.part<=38","false")) return {};
        return whole.substr(0,at)+start+first+tail;
    }
    // What leaves the holes, cut out of the text for the panels, as a shader of its own. Empty when there are holes elsewhere.
    static std::string holes(const std::string& panels){
        static constexpr char start[]="float4 ps(Varying v):SV_Target{",from[]="    if((v.part>=8 && v.part<=11)",to[]="    float3 n=normalize(v.normal);";
        const auto at=panels.find(start),a=at==std::string::npos?at:panels.find(from,at),b=a==std::string::npos?a:panels.find(to,a);
        if(b==std::string::npos || panels.find("discard",b)!=std::string::npos || panels.find("clip(",b)!=std::string::npos) return {};
        return panels.substr(0,at)+"void ps(Varying v){\n"+panels.substr(a,b-a)+"}\n";
    }
    // whole: the text of the shader, or of anything it is drawn with before. panels, picture: the two pipelines that have it.
    void start(ID3D12Device* d,std::string whole,const D3D12_GRAPHICS_PIPELINE_STATE_DESC& panels,const D3D12_GRAPHICS_PIPELINE_STATE_DESC& picture,
               ID3D12RootSignature* root,ID3DBlob* vs){
        stop();
        const unsigned mask=wanted();
        if(!mask || panels.InputLayout.NumElements!=3) return;
        auto job=std::make_shared<Job>();
        job->device=d;job->root=root;job->vs=vs;job->whole=std::move(whole);
        std::copy_n(panels.InputLayout.pInputElementDescs,3,job->places.begin());
        job->panels=panels;job->picture=picture;
        for(auto* p:{&job->panels,&job->picture}){
            p->InputLayout={job->places.data(),3};
            p->pRootSignature=job->root.Get();
            p->VS={job->vs->GetBufferPointer(),job->vs->GetBufferSize()};
        }
#ifdef AC6VR_SIMULATED_XR
        if(packing()){run(*job,mask);work=std::move(job);return;}
#endif
        // Not std::async: leaving the game would wait for the compiler. The addon is pinned, and the job holds what it needs.
        try{std::thread([job,mask]{run(*job,mask);}).detach();}
        catch(...){LOGE("Short cabin shaders: no thread");return;}
        work=std::move(job);
    }
    void stop(){
        if(work) work->stop=true;
        work.reset();
    }
    // Null until it is there.
    ID3D12PipelineState* ready(Kind k) const {return work && work->there[k].load(std::memory_order_acquire)?work->made[k].Get():nullptr;}
    // The depth of the panels alone, to be drawn before ready(shell). Null: ready(shell) does without.
    ID3D12PipelineState* first(bool dark=false) const {
        const auto k=dark?Kind(shell+things):shell;
        return ready(k) && work->laid[k]?work->depth.Get():nullptr;
    }
    // ready(shell), but over what is there and no more than its share: for the back of the seat while it is thin (seat_veil.hpp). It leaves the depth as it is.
    ID3D12PipelineState* thin(bool dark=false) const {
        const auto k=dark?Kind(shell+things):shell;
        return ready(k)?work->over_[k].Get():nullptr;
    }
#ifdef AC6VR_SIMULATED_XR
    unsigned wait() const {
        while(work && !work->over) Sleep(20);
        unsigned n=0;
        for(unsigned k=0;k<kinds;++k) if(ready(Kind(k))) n|=1u<<k;
        return n;
    }
#endif
    ~CabinShort(){stop();}
    CabinShort()=default;
    CabinShort(const CabinShort&)=delete;
    CabinShort& operator=(const CabinShort&)=delete;
    // Cockpit{} takes the place of a cockpit that is closed.
    CabinShort(CabinShort&&) noexcept=default;
    CabinShort& operator=(CabinShort&& o) noexcept {
        if(this!=&o){stop();work=std::move(o.work);}
        return *this;
    }
private:
#ifdef AC6VR_SIMULATED_XR
    static bool packing(){return GetEnvironmentVariableW(L"AC6VR_SHADER_PACK",nullptr,0)>1;}
#endif
    struct Job {
        Ptr<ID3D12Device> device;
        Ptr<ID3D12RootSignature> root;
        Ptr<ID3DBlob> vs;
        std::string whole,depthText;
        std::array<D3D12_INPUT_ELEMENT_DESC,3> places{};
        D3D12_GRAPHICS_PIPELINE_STATE_DESC panels{},picture{};
        Ptr<ID3D12PipelineState> made[kinds],depth;   // depth: one for both hours, made once
        Ptr<ID3D12PipelineState> over_[kinds];        // the panels again, mixed with what is behind them; written before `there`
        bool laid[kinds]{};                           // drawn behind that depth; written before `there`
        std::atomic<bool> there[kinds]{},stop{},over{};
    };
    static bool before(Job& job,const std::string& text){
        wchar_t v[4]{};
        if(text.empty() || GetEnvironmentVariableW(L"AC6VR_CABIN_FIRST",v,4)==1 && v[0]==L'0') return false;
        if(job.depth) return text==job.depthText;     // never replaced: the pictures may be drawn with it already
        Ptr<ID3DBlob> ps,error;
        auto desc=job.panels;
        if(FAILED(shadercache::compile(text.data(),text.size(),"cockpit","ps","ps_5_0",0,&ps,&error))){
            LOGE("Depth of the cabin: %s",error?static_cast<char*>(error->GetBufferPointer()):"no shader");
            return false;
        }
        desc.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask=0;
        if(FAILED(job.device->CreateGraphicsPipelineState(&desc,IID_PPV_ARGS(&job.depth)))) return false;
        job.depthText=text;
        return true;
    }
    static void run(Job& job,unsigned mask) noexcept {
        // Behind the game's own threads: it takes seconds, once for a version (shader_cache.hpp).
        SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_LOWEST);
        try{
            for(unsigned k=0;k<kinds && !job.stop;++k){
                if(!(mask>>k&1)) continue;
                static constexpr const char* names[kinds]{"pilot","monitor","panels","pilot in the dark","monitor in the dark","panels in the dark"};
                const auto since=GetTickCount64();
                const auto source=text(job.whole,Kind(k));
                Ptr<ID3DBlob> ps,error;
                if(source.empty() || FAILED(shadercache::compile(source.data(),source.size(),"cockpit","ps","ps_5_0",0,&ps,&error))){
                    LOGE("Short cabin shader, %s: %s",names[k],error?static_cast<char*>(error->GetBufferPointer()):"another text");
#ifdef AC6VR_SIMULATED_XR
                    std::fprintf(stderr,"Short cabin shader, %s: %s\n",names[k],error?static_cast<char*>(error->GetBufferPointer()):"another text");
#endif
                    continue;
                }
                auto desc=k%things==monitor?job.picture:job.panels;
                desc.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
                if(k%things==shell && !job.stop){
                    auto mixed=job.picture;
                    mixed.PS=desc.PS;
                    mixed.BlendState.RenderTarget[0].RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_RED|D3D12_COLOR_WRITE_ENABLE_GREEN|D3D12_COLOR_WRITE_ENABLE_BLUE;
                    if(FAILED(job.device->CreateGraphicsPipelineState(&mixed,IID_PPV_ARGS(&job.over_[k])))) job.over_[k].Reset();
                }
                if(k%things==shell && !job.stop && before(job,holes(source))){
                    job.laid[k]=true;
                    desc.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_LESS_EQUAL;
                    desc.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
                }
                if(job.stop || FAILED(job.device->CreateGraphicsPipelineState(&desc,IID_PPV_ARGS(&job.made[k])))) continue;
                job.there[k].store(true,std::memory_order_release);
                LOGI("Short cabin shader, %s: after %.1f s",names[k],(GetTickCount64()-since)*.001);
            }
        }catch(...){LOGE("Short cabin shaders: out of memory");}
        job.whole.clear();job.depthText.clear();
        job.over=true;
    }
    std::shared_ptr<Job> work;
};
}
