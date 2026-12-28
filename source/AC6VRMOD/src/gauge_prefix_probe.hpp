#pragma once
// Isolated AC TEST experiment. The live redirector must never include this file.
// A caller-owned WARP fixture knows ALL current bindings and state transitions.
// A captured log does not grant a lease on the real render target.
#ifndef AC6VR_GAUGE_PREFIX_WARP
#error The gauge prefix probe requires the dedicated WARP test target.
#endif
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <array>
#include <algorithm>
#include <cstring>
#include "hud_delta_retirement.hpp"

namespace huddelta::prefix {
using Microsoft::WRL::ComPtr;
// White is still unbound at #2's clear. Bind it before sampling the
// original, so that all six reads refer to an unbound surface.
enum Step : unsigned { originalBefore,whiteBefore,originalAfter,blackBefore,whiteAfter,blackAfter,steps };
struct Region {
    unsigned x,y,w,h,pitch,offset;
};
inline constexpr Region zones[]={{742,890,437,18,1792,0},{1292,904,171,28,768,32256}};
inline constexpr unsigned block=53760, bytes=steps*block;
static_assert(1792*18==32256 && 32256+768*28==block && block%512==0);

struct Support {
    unsigned changed{},rgb{},alpha{},left{},top{},right{},bottom{};
    void note(unsigned x,unsigned y,unsigned bits){
        if(!bits)return;
        if(!changed){left=x;top=y;}
        ++changed;rgb+=bool(bits&0xffffffu);alpha+=bool(bits>>24);
        left=std::min(left,x);top=std::min(top,y);
        right=std::max(right,x+1);bottom=std::max(bottom,y+1);
    }
};
struct Summary {
    Support original,dark,light,second;
    unsigned overlap{},prior{};
};
struct Stamp {
    unsigned frame{},list{},present{},firstDraw{};
    int64_t qpc{};
    uint64_t recording{};
    bool operator==(const Stamp&) const=default;
    bool valid()const{return frame && list && present==61 && firstDraw==1 && qpc>0 && recording;}
};
struct Result {
    Stamp stamp{};
    Summary acs{},boost{};
};
inline bool summarize(const unsigned char* data,size_t length,const Stamp& key,Result& out){
    if(!data || length!=bytes || !key.valid())return false;
    Result r{key};
    for(const auto& z:zones){
        Summary& s=z.x==zones[0].x?r.acs:r.boost;
        for(unsigned y=0;y<z.h;++y)for(unsigned x=0;x<z.w;++x){
            auto at=[&](unsigned n){
                uint32_t v;
                std::memcpy(&v,data+n*block+z.offset+y*z.pitch+4*x,4);
                return v;
            };
            // The #2 clear is an independently observed precondition.
            if(at(blackBefore)!=0 || at(whiteBefore)!=0xffffffffu)return false;
            const auto a=at(originalBefore),b=at(originalAfter),one=a^b;
            const auto dark=at(blackBefore)^at(blackAfter),light=at(whiteBefore)^at(whiteAfter);
            const auto two=dark|light;
            s.original.note(z.x+x,z.y+y,one);
            s.dark.note(z.x+x,z.y+y,dark);
            s.light.note(z.x+x,z.y+y,light);
            s.second.note(z.x+x,z.y+y,two);
            s.overlap+=one && two;s.prior+=a!=0;
        }
    }
    out=r;return true;
}

// Single owner. No COM releases from a callback, no recycled command-list
// token, and no analysis or release while a list can still be submitted.
class Capture {
    Stamp key{};
    unsigned next{};
    Retirement life{};
    ComPtr<ID3D12Resource> src[3],read;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    bool closed{},published{};
    bool fail(){life.cancel();return false;}
public:
    Capture()=default;
    Capture(const Capture&)=delete;
    Capture& operator=(const Capture&)=delete;
    ~Capture(){
        if(life.next()==Retirement::release)return;
        for(auto& s:src)(void)s.Detach();
        (void)read.Detach();(void)queue.Detach();(void)list.Detach();(void)fence.Detach();
    }
    bool open(Stamp stamp,ID3D12CommandQueue* q,ID3D12GraphicsCommandList* cmd,
              ID3D12Resource* original,ID3D12Resource* black,ID3D12Resource* white){
        if(key.valid() || life.discard || !stamp.valid() || !q || !cmd || !original || !black || !white ||
           original==black || original==white || black==white ||
           q->GetDesc().Type!=D3D12_COMMAND_LIST_TYPE_DIRECT || cmd->GetType()!=q->GetDesc().Type)return false;
        ComPtr<ID3D12Device> device;
        ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter1> warp;DXGI_ADAPTER_DESC1 desc{};
        if(FAILED(q->GetDevice(IID_PPV_ARGS(&device))) || FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) ||
           FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) || FAILED(warp->GetDesc1(&desc)))return false;
        const auto id=device->GetAdapterLuid();
        if(!(desc.Flags&DXGI_ADAPTER_FLAG_SOFTWARE) || id.HighPart!=desc.AdapterLuid.HighPart ||
           id.LowPart!=desc.AdapterLuid.LowPart)return false;
        auto same=[&](ID3D12DeviceChild* o){
            ComPtr<ID3D12Device> owner;
            return SUCCEEDED(o->GetDevice(IID_PPV_ARGS(&owner))) && owner.Get()==device.Get();
        };
        if(!same(cmd))return false;
        for(auto r:{original,black,white}){
            auto d=r->GetDesc();
            if(!same(r) || d.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
               d.Width!=1920 || d.Height!=1080 || d.MipLevels!=1 || d.DepthOrArraySize!=1 ||
               d.SampleDesc.Count!=1 || d.Format!=DXGI_FORMAT_R8G8B8A8_UNORM ||
               d.Flags!=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)return false;
        }
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
        heap.CreationNodeMask=heap.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC r{};
        r.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;r.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        r.Height=r.SampleDesc.Count=1;r.DepthOrArraySize=r.MipLevels=1;r.Width=bytes;
        if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&r,
           D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&read))) ||
           FAILED(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence))))return fail();
        key=stamp;queue=q;list=cmd;
        src[0]=original;src[1]=black;src[2]=white;
        return true;
    }
    struct Proof {
        Stamp stamp;
        ID3D12GraphicsCommandList* cmd;
        ID3D12Resource* resource;
        unsigned rank;
        bool passClosed,unbound,stateRT,unpredicated,clearOfQueries,isolated;
    };
    bool visit(Step stage,const Proof& s){
        constexpr unsigned source[]={0,2,0,1,2,1};
        constexpr unsigned rank[]={1,2,2,2,3,3};
        if(closed || life.discard || !key.valid() || stage!=next || next>=steps || s.stamp!=key ||
           s.cmd!=list.Get() || s.resource!=src[source[next]].Get() || s.rank!=rank[next] ||
           !s.passClosed || !s.unbound || !s.stateRT || !s.unpredicated || !s.clearOfQueries || !s.isolated)
            return fail();
        if(!next && !life.record(key.recording,uintptr_t(queue.Get())))return fail();
        D3D12_RESOURCE_BARRIER b{};
        b.Transition={s.resource,0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};
        D3D12_TEXTURE_COPY_LOCATION a{},dst{};
        a.pResource=s.resource;a.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource=read.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        list->ResourceBarrier(1,&b);
        for(const auto& z:zones){
            D3D12_BOX box{z.x,z.y,0,z.x+z.w,z.y+z.h,1};
            dst.PlacedFootprint={next*block+z.offset,{DXGI_FORMAT_R8G8B8A8_UNORM,z.w,z.h,1,z.pitch}};
            list->CopyTextureRegion(&dst,0,0,0,&a,&box);
        }
        std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
        list->ResourceBarrier(1,&b);
        ++next;
        return true;
    }
    void cancel(){life.cancel();}
    bool submitted(uint64_t token,ID3D12CommandQueue* q){
        const bool ok=life.notify(token,uintptr_t(q));
        closed=true;
        if(!ok || next!=steps || token!=key.recording)return fail();
        return true;
    }
    void retired(uint64_t token){life.reset(token);closed=true;}
    bool safe()const{return life.next()==Retirement::release;}
    // Called only after retirement (command list reset) and real execution.
    // The mock owner polls for completion. No GPU wait or fence in a draw hook.
    bool poll(Stamp matched,Result& out){
        if(!key.valid() || published || !life.recording)return false;
        if(key!=matched)life.cancel();
        if(life.next()==Retirement::signal){
            life.queued(SUCCEEDED(queue->Signal(fence.Get(),1)));return false;
        }
        if(life.next()==Retirement::poll)life.completed(fence->GetCompletedValue());
        if(!life.safe || life.discard || life.executions!=1 || next!=steps)return false;
        D3D12_RANGE range{0,bytes},none{};
        void* data=nullptr;
        if(FAILED(read->Map(0,&range,&data)) || !data)return fail();
        const bool ok=summarize(static_cast<const unsigned char*>(data),bytes,key,out);
        read->Unmap(0,&none);
        if(!ok)return fail();
        published=true;
        return true;
    }
};
}
