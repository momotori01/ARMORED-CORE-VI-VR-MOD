#pragma once
#include "camera.hpp"
#include "config.h"
#include "log.h"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <wrl/client.h>

namespace ac6::actest {
// Exactly one flat Present. No XR view, inferred AP, target or depth.
// The counter is the Present callback time, not monitor scanout or XrTime.
#pragma pack(push,1)
struct Header {
    char magic[8]={'A','C','6','D','S','P','0','1'};
    uint32_t width{},height{},format{},coreFrame{},present{},reads{},writes{};
    int64_t qpc{},frequency{};
    Camera camera{};
    float vertical{};
};
#pragma pack(pop)
static_assert(sizeof(Header)==104);
inline bool measured(const Observed& o){
    return o.reads==1 && o.writes==1 && !o.drawn && o.base.usable() &&
           o.fov>.1f && o.fov<3.14f;
}
inline bool regular(const std::wstring& file){
    auto attr=GetFileAttributesW(file.c_str());
    return attr!=INVALID_FILE_ATTRIBUTES && !(attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));
}
inline bool dedicated(const std::wstring& dir,bool garage=false){
    auto end=dir.size();
    if(end<(garage?25u:28u) || dir.back()!=L'\\') return false;
    auto pos=dir.find_last_of(L"\\/",end-2);
    auto leaf=dir.substr(pos==std::wstring::npos?0:pos+1);
    const unsigned first=garage?5u:8u;
    if(!leaf.starts_with(garage?L"core-":L"ac-test-") || leaf.size()<first+18 ||
       leaf[first+8]!=L'-' || leaf.substr(first+15)!=L"-"+std::to_wstring(GetCurrentProcessId())+L"\\") return false;
    for(unsigned i=first;i<first+15;++i)
        if(i!=first+8 && (leaf[i]<L'0' || leaf[i]>L'9')) return false;
    auto attr=GetFileAttributesW(dir.substr(0,end-1).c_str());
    return attr!=INVALID_FILE_ATTRIBUTES && (attr&FILE_ATTRIBUTE_DIRECTORY) && !(attr&FILE_ATTRIBUTE_REPARSE_POINT);
}

// Two lossless planes on the same direct queue as HudMirrorPanel. Never map a
// pending copy. Keep the command list and both sources alive until completion.
struct Readback {
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    Ptr<ID3D12Resource> src[2],buffer;
    Ptr<ID3D12CommandAllocator> allocator;
    Ptr<ID3D12GraphicsCommandList> list;
    Ptr<ID3D12Fence> fence;
    UINT pitch{};
    UINT64 plane{};
    const char* failure=nullptr;
    bool fail(const char* stage,HRESULT hr=E_INVALIDARG,int index=-1){
        failure=stage;
        LOGW("AC TEST readback failed stage=%s plane=%d hr=0x%08lX",stage,index,(unsigned long)hr);
        return false;
    }
    // A resource's GetDevice may return a proxy while get_native gives the
    // underlying device. Never accept an adapter LUID as proof of ownership.
    // For distinct COM identities require a round trip through the very same
    // device's private storage. No GPU submission, fence wait or persistent tag.
    static HRESULT sameDevice(ID3D12Object* device,ID3D12Object* owner){
        if(!device || !owner) return E_POINTER;
        if(device==owner) return S_OK;
        Ptr<IUnknown> a,b;
        HRESULT hr=device->QueryInterface(IID_PPV_ARGS(&a));
        if(FAILED(hr)) return hr;
        hr=owner->QueryInterface(IID_PPV_ARGS(&b));
        if(FAILED(hr)) return hr;
        if(a && a.Get()==b.Get()) return S_OK;
        static constexpr GUID key={0xfd1a15bb,0x7823,0x4fa6,{0xa3,0xd8,0x8e,0xd0,0x31,0x17,0xc1,0xa6}};
        UINT size=0;
        hr=device->GetPrivateData(key,&size,nullptr);
        if(hr!=DXGI_ERROR_NOT_FOUND) return FAILED(hr)?hr:E_UNEXPECTED;
        LARGE_INTEGER token{},observed{};
        if(!QueryPerformanceCounter(&token) || !token.QuadPart) return E_FAIL;
        hr=device->SetPrivateData(key,sizeof(token),&token);
        if(FAILED(hr)) return hr;
        size=sizeof(observed);
        hr=owner->GetPrivateData(key,&size,&observed);
        const HRESULT cleanup=device->SetPrivateData(key,0,nullptr);
        if(FAILED(cleanup)) return cleanup;
        if(FAILED(hr)) return hr;
        return size==sizeof(token) && token.QuadPart==observed.QuadPart ? S_OK : E_FAIL;
    }
    static bool compatible(DXGI_FORMAT resource,DXGI_FORMAT view){
        return resource==view ||
            (resource==DXGI_FORMAT_R8G8B8A8_TYPELESS &&
             (view==DXGI_FORMAT_R8G8B8A8_UNORM || view==DXGI_FORMAT_R8G8B8A8_UNORM_SRGB)) ||
            (resource==DXGI_FORMAT_B8G8R8A8_TYPELESS &&
             (view==DXGI_FORMAT_B8G8R8A8_UNORM || view==DXGI_FORMAT_B8G8R8A8_UNORM_SRGB)) ||
            (resource==DXGI_FORMAT_R10G10B10A2_TYPELESS && view==DXGI_FORMAT_R10G10B10A2_UNORM);
    }
    bool begin(const ervr::Dx12Frame& f,const ervr::HudFrame& h,bool validateOnly=false){
        LOGI("AC TEST readback frame=%ux%u fmt=%u HUD=%ux%u fmt=%u",f.width,f.height,
             unsigned(f.format),h.width,h.height,unsigned(h.format));
        if(fence) return fail("already-started");
        if(!f.device || !f.queue || f.queue->GetDesc().Type!=D3D12_COMMAND_LIST_TYPE_DIRECT)
            return fail("direct-queue");
        if(!h.valid || !h.tex || !h.texOverWhite) return fail("missing-plane");
        if(h.tex==h.texOverWhite || h.tex==f.backBuffer || h.texOverWhite==f.backBuffer)
            return fail("aliased-plane");
        if(!h.width || !h.height || h.width>3840 || h.height>2160 ||
           h.width!=f.width || h.height!=f.height) return fail("dimensions");
        if(h.format!=DXGI_FORMAT_R8G8B8A8_UNORM && h.format!=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB &&
           h.format!=DXGI_FORMAT_B8G8R8A8_UNORM && h.format!=DXGI_FORMAT_B8G8R8A8_UNORM_SRGB &&
           h.format!=DXGI_FORMAT_R10G10B10A2_UNORM) return fail("hud-format");
        Ptr<ID3D12Device> d;
        HRESULT hr=f.queue->GetDevice(IID_PPV_ARGS(&d));
        if(FAILED(hr)) return fail("queue-GetDevice",hr);
        hr=sameDevice(d.Get(),f.device);
        if(FAILED(hr)) return fail("queue-owner",hr);
        DXGI_FORMAT storage=DXGI_FORMAT_UNKNOWN;
        for(int i=0;i<2;++i){
            auto s=i?h.texOverWhite:h.tex;
            auto a=s->GetDesc();
            Ptr<ID3D12Device> owner;
            hr=s->GetDevice(IID_PPV_ARGS(&owner));
            LOGI("AC TEST readback plane=%d dim=%u %llux%u fmt=%u mips=%u layers=%u samples=%u flags=0x%X queueNative=%d resourceNative=%d",
                 i,unsigned(a.Dimension),a.Width,a.Height,unsigned(a.Format),unsigned(a.MipLevels),
                 unsigned(a.DepthOrArraySize),a.SampleDesc.Count,unsigned(a.Flags),d.Get()==f.device,owner.Get()==d.Get());
            if(FAILED(hr)) return fail("resource-GetDevice",hr,i);
            hr=sameDevice(d.Get(),owner.Get());
            if(FAILED(hr)) return fail("resource-owner",hr,i);
            if(a.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || a.Width!=h.width || a.Height!=h.height ||
               a.MipLevels!=1 || a.SampleDesc.Count!=1 || a.DepthOrArraySize!=1 ||
               !(a.Flags&D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)) return fail("resource-desc",E_INVALIDARG,i);
            if(!compatible(a.Format,h.format) || (i && storage!=a.Format))
                return fail("resource-format",E_INVALIDARG,i);
            storage=a.Format;
        }
        if(validateOnly)return true; // Descriptor and owner checks only. No commands or retained RT.
        src[0]=h.tex;src[1]=h.texOverWhite;
        pitch=(4*h.width+255u)&~255u;
        plane=(UINT64(pitch)*h.height+511u)&~511ull;
        D3D12_RESOURCE_DESC r{};
        r.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        r.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        r.Width=plane*2;r.Height=r.MipLevels=r.DepthOrArraySize=r.SampleDesc.Count=1;
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
        constexpr auto direct=D3D12_COMMAND_LIST_TYPE_DIRECT;
        hr=d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&r,
                D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&buffer));
        if(FAILED(hr)) return fail("CreateCommittedResource",hr);
        hr=d->CreateCommandAllocator(direct,IID_PPV_ARGS(&allocator));
        if(FAILED(hr)) return fail("CreateCommandAllocator",hr);
        hr=d->CreateCommandList(0,direct,allocator.Get(),nullptr,IID_PPV_ARGS(&list));
        if(FAILED(hr)) return fail("CreateCommandList",hr);
        hr=d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence));
        if(FAILED(hr)) return fail("CreateFence",hr);
        for(unsigned i=0;i<2;++i){
            auto t=src[i].Get();
            D3D12_RESOURCE_BARRIER b{};
            b.Transition={t,0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};
            list->ResourceBarrier(1,&b);
            D3D12_TEXTURE_COPY_LOCATION from{},to{};
            from.pResource=t;
            to.pResource=buffer.Get();to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            to.PlacedFootprint={i*plane,{storage,h.width,h.height,1,pitch}};
            list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
            std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
            list->ResourceBarrier(1,&b);
        }
        hr=list->Close();
        if(FAILED(hr)) return fail("Close",hr);
        ID3D12CommandList* work[]={list.Get()};
        f.queue->ExecuteCommandLists(1,work);
        hr=f.queue->Signal(fence.Get(),1);
        if(FAILED(hr)) return fail("Signal",hr);
        return true;
    }
};

struct DisplayProbe {
    enum class Purpose { ordinary,qualifySeat,seatSample,garageOnly };
    Purpose purpose=Purpose::ordinary;
    bool garageOnly() const {return purpose==Purpose::garageOnly;}
    const wchar_t* partialName() const {return garageOnly()?L"garage-hud.partial":L"display.partial";}
    const wchar_t* finalName() const {return garageOnly()?L"garage-hud.ac6hud":L"display.ac6hud";}
    enum class Phase { idle,seek,copy,done };
    Phase phase=Phase::idle;
    bool enabled{};
    std::wstring dir;
    uint64_t started{};
    unsigned presents{},tries{},cameraHits{},hudHits{},row{};
    Header header{};
    Readback gpu;
    FILE* stream=nullptr;
    void setup(bool dedicatedMode){
        if(!dedicatedMode) return;
        auto& c=ervr::Cfg();
        c.hudTarget="auto";c.hudFirstDraw=1;
        c.hudKey="dual";c.hudRedirectWithoutVR=true;c.hudMirrorPanel=true;
        ervr::HudRegisterEvents();
        ervr::HudSetEnabledOverride(0);
        ervr::HudOnPresent(nullptr); // disable the census until the accepted request
        enabled=true;
    }
    void end(const char* why){
        if(stream){fclose(stream);stream=nullptr;}
        LOGI("%s display: %s, passes=%u camera=%u hud=%u",garageOnly()?"GARAGE":"AC TEST",why,tries,cameraHits,hudHits);
        phase=Phase::done;
    }
    void drain(){
        const auto v=gpu.fence->GetCompletedValue();
        if(v==UINT64_MAX){
            Readback::Ptr<ID3D12Device> device;
            auto hr=gpu.fence->GetDevice(IID_PPV_ARGS(&device));
            gpu.fail("GetCompletedValue",FAILED(hr)?hr:device->GetDeviceRemovedReason());
            end("device removed during copy");return;
        }
        if(GetTickCount64()-started>15000){end(v?"save timeout":"fence timeout");return;}
        if(!v) return;
        auto partial=dir+partialName();
        if(!stream){
            stream=_wfopen(partial.c_str(),L"wbx");
            if(!stream || fwrite(&header,1,sizeof(header),stream)!=sizeof(header)){end("header failed");return;}
        }
        const auto bytes=header.width*4;
        const auto last=std::min(2*header.height,row+std::max(1u,2097152u/bytes));
        BYTE* p=nullptr;
        auto hr=gpu.buffer->Map(0,nullptr,reinterpret_cast<void**>(&p));
        if(FAILED(hr)){gpu.fail("Map",hr);end("map failed");return;}
        for(;row<last;++row){
            auto start=p+(row/header.height)*gpu.plane+(row%header.height)*gpu.pitch;
            if(fwrite(start,1,bytes,stream)!=bytes) break;
        }
        D3D12_RANGE none{};gpu.buffer->Unmap(0,&none);
        if(row<last){end("write failed");return;}
        if(row==2*header.height){
            bool ok=fclose(stream)==0;stream=nullptr;
            ok=ok && !regular(dir+L"inspect.stop") &&
               MoveFileW(partial.c_str(),(dir+finalName()).c_str());
            end(ok?"saved":"publish refused");
            gpu={};
        }
    }
    // accepted is the controls session's validated ac-test.start edge/level.
    // Never parse, move or acknowledge its request or drive the controls here.
    void tick(const std::wstring& folder,bool accepted,bool keep,void* sc,const ervr::Dx12Frame& f,
              const Observed& o,unsigned coreFrame,int64_t qpc,std::atomic<bool>& active){
        if(!enabled || phase==Phase::done) return;
        if(phase==Phase::idle){
            if(!accepted) return;
            if(!keep || !dedicated(folder,garageOnly()) || regular(folder+L"inspect.stop") ||
               regular(folder+finalName()) || regular(folder+partialName())){
                end("request refused");return;
            }
            if(garageOnly()) std::memcpy(header.magic,"AC6GAR01",8);
            dir=folder;started=GetTickCount64();phase=Phase::seek;
            ervr::HudSetEnabledOverride(1);
        }
        ++presents; // number of callbacks since the controls session accepted the request
        bool stop=!keep || dir!=folder || regular(dir+L"inspect.stop");
        if(phase==Phase::copy){
            if(stop) end("cancelled");else drain();
            return;
        }
        ervr::HudFrame h{};
        // Discard the pass that accepted the request. Its draws predate it.
        bool got=tries && ervr::HudTakeFrame(h);
        if(got) ervr::HudMirrorPanel(f);
        if(stop) end("cancelled");
        else if(purpose==Purpose::qualifySeat && (presents>=61 || got)){
            // The original trial gate still requires a measured, live pair.
            // Leave the one readback and all three delta snapshots to the seat.
            const bool camera=measured(o);
            cameraHits+=camera;hudHits+=got;
            if(presents==61 && camera && got && qpc>0 && h.width==1920 && h.height==1080 &&
               h.format==DXGI_FORMAT_R8G8B8A8_UNORM && gpu.begin(f,h,true)){
                header.coreFrame=coreFrame;header.present=presents;header.qpc=qpc;
                LOGI("AC TEST seat HUD qualified core=%u qpc=%lld",coreFrame,(long long)qpc);
                end("seat qualified");
            }else end("seat qualification failed");
        }
        else if(tries){
            bool camera=measured(o);
            cameraHits+=camera;hudHits+=got;
            const bool supported=!garageOnly() || (coreFrame && h.width==1920 && h.height==1080 &&
                                                   h.format==DXGI_FORMAT_R8G8B8A8_UNORM);
            if(camera && got && supported && h.texOverWhite && qpc>0){
                LOGI("%s matched dual HUD core=%u present=%u qpc=%lld",garageOnly()?"GARAGE":"AC TEST",coreFrame,presents,(long long)qpc);
                LARGE_INTEGER frequency{};
                if(!QueryPerformanceFrequency(&frequency) || frequency.QuadPart<=0) end("invalid QPC frequency");
                else if(!gpu.begin(f,h)) end("readback failed");
                else{
                    header.width=h.width;header.height=h.height;header.format=h.format;
                    header.present=presents;header.coreFrame=coreFrame;
                    header.qpc=qpc;header.frequency=frequency.QuadPart;
                    header.camera=o.base;header.vertical=o.fov;header.reads=o.reads;header.writes=o.writes;
                    phase=Phase::copy;
                }
            }else if(purpose==Purpose::seatSample || (garageOnly() && got) || tries>=180 || GetTickCount64()-started>8000)
                end("no matched dual HUD and camera");
        }
        ++tries;
        const bool seek=phase==Phase::seek;
        if(!seek) ervr::HudSetEnabledOverride(0);
        // GameERPlayerActive() gates redirect and relearning in ac6_hud.cpp.
        bool previous=active.exchange(seek);
        ervr::HudOnPresent(sc);
        active.store(previous);
    }
};
} // namespace ac6::actest
