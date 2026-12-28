#pragma once
#include "garage_inspect.hpp"
#include "ac6_blit.h"
#include "background_input.hpp"
#include "log.h"
#include <wrl/client.h>
#include <fstream>
#include <string>
#include <vector>

namespace ac6::inspect {
using Microsoft::WRL::ComPtr;
using Step=BOOL (*)(HWND,unsigned);
inline bool foreground(HWND w){
    return w && background::focused(w);
}
inline bool supported(const D3D12_RESOURCE_DESC& d,Pixels& pixels){
    if(d.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.SampleDesc.Count!=1 ||
       d.DepthOrArraySize!=1 || d.MipLevels!=1 || !d.Width || !d.Height ||
       d.Width>3840 || d.Height>2160 || d.Width*d.Height>3840ull*2160) return false;
    switch(d.Format){
    case DXGI_FORMAT_R8G8B8A8_UNORM:case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        pixels=Pixels::RGBA;return true;
    case DXGI_FORMAT_B8G8R8A8_UNORM:case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        pixels=Pixels::BGRA;return true;
    case DXGI_FORMAT_R10G10B10A2_UNORM:pixels=Pixels::RGB10;return true;
    default:return false;
    }
}

// When a single step is requested, recheck the selected rectangle on the
// actual swap chain. No second full-frame readback or disk image. The next
// Present polls the fence; do not wait or release in-flight work on timeout.
struct Check {
    ComPtr<ID3D12Resource> readback;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> commands;
    ComPtr<ID3D12Fence> fence;
    std::vector<uint8_t> baseline;
    bool mapped{};
    unsigned pitch{};
    bool begin(ID3D12CommandQueue* queue,ID3D12Resource* source,Crop r,
               const std::wstring& image,unsigned width,unsigned height){
        std::ifstream f(image.c_str(),std::ios::binary);
        auto header="P6\n"+std::to_string(width)+" "+std::to_string(height)+"\n255\n";
        std::string actual(header.size(),'\0');
        if(!f.read(actual.data(),actual.size()) || actual!=header) return false;
        baseline.resize(3*r.w*r.h);
        for(unsigned y=0;y<r.h;++y){
            f.seekg(header.size()+3*((r.y+y)*width+r.x));
            if(!f.read(reinterpret_cast<char*>(baseline.data()+3*y*r.w),3*r.w)) return false;
        }
        ComPtr<ID3D12Device> d;
        if(FAILED(queue->GetDevice(IID_PPV_ARGS(&d)))) return false;
        pitch=(r.w*4+255u)&~255u;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width=pitch*r.h;
        desc.Height=desc.SampleDesc.Count=1;
        desc.DepthOrArraySize=desc.MipLevels=1;
        desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
        constexpr auto direct=D3D12_COMMAND_LIST_TYPE_DIRECT;
        if(FAILED(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
            D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&readback))) ||
           FAILED(d->CreateCommandAllocator(direct,IID_PPV_ARGS(&allocator))) ||
           FAILED(d->CreateCommandList(0,direct,allocator.Get(),nullptr,IID_PPV_ARGS(&commands))) ||
           FAILED(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)))) return false;
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition={source,0,D3D12_RESOURCE_STATE_PRESENT,D3D12_RESOURCE_STATE_COPY_SOURCE};
        commands->ResourceBarrier(1,&barrier);
        D3D12_TEXTURE_COPY_LOCATION dst{},src{};
        dst.pResource=readback.Get();
        dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint.Footprint={source->GetDesc().Format,r.w,r.h,1,pitch};
        src.pResource=source;
        src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        D3D12_BOX box{r.x,r.y,0,r.x+r.w,r.y+r.h,1};
        commands->CopyTextureRegion(&dst,0,0,0,&src,&box);
        std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);
        commands->ResourceBarrier(1,&barrier);
        if(FAILED(commands->Close())) return false;
        ID3D12CommandList* work[]{commands.Get()};
        queue->ExecuteCommandLists(1,work);
        return SUCCEEDED(queue->Signal(fence.Get(),1));
    }
    bool same(Crop r,Pixels pixels,bool hud=false){
        void* data{};
        D3D12_RANGE read{0,pitch*r.h},empty{};
        if(FAILED(readback->Map(0,&read,&data))) return false;
        const std::span<const uint8_t> current{static_cast<uint8_t*>(data),data?read.End:0};
        mapped=data!=nullptr;
        bool ok=data && (hud?trainerHudMatch(r,baseline,current,pitch,pixels):
                            matches(r,baseline,current,pitch,pixels));
        readback->Unmap(0,&empty);
        return ok;
    }
};

struct Session {
    Review review;
    Trainer trainer;
    Check check,prompt;
    Step send{};
    bool (*requestTest)(HWND){};
    bool (*released)(){};
    unsigned testRequestImage{};
    bool acTestStarted{},operationConfirmed{};
    HWND window{};
    enum class Phase { Settle, Saving, Await, Verify } phase=Phase::Settle;
    uint64_t until{},nextPoll{},published{},began{};
    unsigned number{},frame{},width{},height{};
    bool stale{};
    unsigned imageLimit()const{return trainer.active()?Trainer::limit:Review::limit;}
    bool trainerReady(uint64_t now) const {
        return review.acTest && review.operation && review.leftUsed && review.locked() &&
               operationConfirmed && testRequestImage && number>testRequestImage &&
               width==1920 && height==1080 && !acTestStarted && !stale &&
               now>=published && now-published<Trainer::validMs &&
               trainer.newer(number,frame) && !trainer.done();
    }
    // The keyboard route does not use a gamepad. Both routes need a newer image.
    bool testImageReady(uint64_t now) const {
        return !trainer.pending && (!trainer.active() || (trainer.done() &&
               number>=trainer.lastImage+2 && frame>trainer.lastFrame && now-published<Trainer::validMs)) &&
               review.acTest && testRequestImage && number>testRequestImage &&
               (review.operation?operationConfirmed:(released && released())) &&
               phase==Phase::Await && !stale && now-published<Review::validMs;
    }
    bool dialogReady(Key key) const {
        return dialog(key) && review.acTest && review.operation && review.stage==2 &&
               (key==Key::TestDialog)==review.leftUsed && testRequestImage && number>testRequestImage;
    }
    Pixels pixels{};
    Command command{};
    std::wstring stem,request;
    static bool exists(const std::wstring& path){
        return GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES;
    }
    bool acceptStart(const std::wstring& folder,uint64_t now){
        const auto path=folder+L"ac-test.start";
        if(!exists(path)) return true;
        if(!testImageReady(now) || exists(request)) return false;
        const auto used=path+L".used";
        if(!MoveFileW(path.c_str(),used.c_str())) return false;
        std::ifstream input(used.c_str(),std::ios::binary);
        char buffer[32]{};
        input.read(buffer,sizeof(buffer));
        if(!input.eof() || input.bad() || !Review::matchesStart(
           {buffer,static_cast<size_t>(input.gcount())},published) || exists(folder+L"inspect.stop")) return false;
        acTestStarted=true;
        LOGI("AC TEST recording accepted on image %u frame %u",number,frame);
        return true;
    }
    // Normal completion or failure returns false for the existing WM_CLOSE
    // path. The title timeout is handled separately, before camera detection.
    template<class Focus>
    bool tick(const std::wstring& folder,HWND w,ID3D12CommandQueue* queue,ID3D12Resource* src,
              unsigned currentFrame,uint64_t now,Focus focused){
        if(!window) window=w;
        if(!w || w!=window || !send || !currentFrame) return false;
        auto d=src->GetDesc();
        Pixels fmt{};
        if(!supported(d,fmt)) return false;
        const bool inFront=focused(w);
        if(!inFront || width!=d.Width || height!=d.Height || fmt!=pixels) stale=true;
        if(stale && (trainer.active() || trainer.pending)){
            LOGW("Inspection trainer stopped image=%u reason=%s phase=%u",number,
                 !inFront?"focus":"surface-or-stale",unsigned(phase));
            return false;
        }
        if(now<nextPoll) return true;
        nextPoll=now+(phase==Phase::Verify?15:150);
        if(exists(folder+L"inspect.stop")) return false;
        if(review.acTest){
            if(!acTestStarted && !acceptStart(folder,now)) return false;
            if(acTestStarted) return !stale;
        }
        switch(phase){
        case Phase::Settle:{
            if(now<until || !focused(w)) return true;
            if(number>=imageLimit()) return false;
            wchar_t name[32]{};
            swprintf_s(name,L"inspect-%03u",++number);
            stem=folder+name;
            auto output=stem+L".ppm";
            if(exists(output) || !ervr::Dx12DumpBackbuffer(queue,src,output.c_str())) return false;
            frame=currentFrame;
            width=unsigned(d.Width);height=d.Height;pixels=fmt;
            stale=false;
            phase=Phase::Saving;
            until=now+6500;
            return true;
        }
        case Phase::Saving:{
            if(now>until) return false;
            auto file=CreateFileW((stem+L".ppm").c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,0,nullptr);
            if(file==INVALID_HANDLE_VALUE) return true;
            LARGE_INTEGER length{};
            bool read=GetFileSizeEx(file,&length)!=FALSE;
            CloseHandle(file);
            auto expected=3ull*width*height+9+std::to_string(width).size()+std::to_string(height).size();
            if(!read || uint64_t(length.QuadPart)!=expected) return false;
            published=now;
            request=stem+L"-"+std::to_wstring(published)+L".req";
            if(exists(request)) return false;
            std::ofstream ready((stem+L".txt").c_str(),std::ios::binary);
            ready<<frame<<'\n'<<published<<'\n'<<(trainer.active()?trainer.stage():review.allowed())<<'\n';
            ready.close();
            if(!ready) return false;
            LOGI("Inspection %u ready frame=%u stage=%u",number,frame,review.stage);
            phase=Phase::Await;
            return true;
        }
        case Phase::Await:{
            if(!exists(request)) return true;
            if(!MoveFileW(request.c_str(),(request+L".used").c_str())) return false;
            std::ifstream input((request+L".used").c_str(),std::ios::binary);
            char buffer[96]{};
            input.read(buffer,sizeof(buffer));
            if(!input.eof() || input.bad() || !input.gcount()) return false;
            std::string_view text(buffer,size_t(input.gcount()));
            while(!text.empty() && (text.back()=='\n' || text.back()=='\r')) text.remove_suffix(1);
            if(number>=imageLimit()) return false;
            phase=Phase::Settle;until=now+Review::settleMs;
            if(trainer.active() && now-published>=Trainer::validMs) return false;
            if(trainer.active() && text=="CAPTURE") return true;
            if(trainer.active() || text.starts_with("TRAINER_")){
                if(!trainerReady(now) || !trainer.parse(text,number,frame,command) ||
                   exists(folder+L"ac-test.start") || !focused(w)) return false;
                if(!check.begin(queue,src,command.area,stem+L".ppm",width,height) ||
                   !prompt.begin(queue,src,command.option,stem+L".ppm",width,height)) return false;
                phase=Phase::Verify;began=now;nextPoll=now;
                return true;
            }
            if(text=="CAPTURE") return true;
            if(text=="LOCK"){review.stage=3;return true;}
            command=review.parse(text,width,height);
            if(dialog(command.key) && !dialogReady(command.key))
                command={};
            if(stale || now-published>=Review::validMs || command.key==Key::None){
                LOGW("Inspection step refused. A new image is required.");
                return true;
            }
            if(!check.begin(queue,src,command.area,stem+L".ppm",width,height)) return false;
            if(command.key==Key::AcTest && (!requestTest ||
               !prompt.begin(queue,src,Review::prompt,stem+L".ppm",width,height))) return false;
            if(dialog(command.key) &&
               !prompt.begin(queue,src,command.option,stem+L".ppm",width,height)) return false;
            phase=Phase::Verify;began=now;nextPoll=now;
            return true;
        }
        case Phase::Verify:{
            auto completed=check.fence->GetCompletedValue();
            const bool sortie=command.key==Key::AcTest;
            const bool second=sortie || dialog(command.key) || trainer.pending;
            const bool hud=trainer.pending && trainer.next<2;
            auto footer=second?prompt.fence->GetCompletedValue():1ull;
            if(completed==UINT64_MAX || footer==UINT64_MAX || now-began>=2000){
                if(trainer.pending) LOGW("Inspection trainer fence failed image=%u area=%llu option=%llu verifyMs=%llu",
                                         number,completed,footer,now-began);
                return false;
            }
            if(!completed || !footer) return true;
            // An expired menu comparison can never commit. Only discard it
            // before send(), after both fences, with a valid signed baseline,
            // no focus loss, no stop and the original ticket still current.
            if(trainer.pending && !hud && now>=began && began>=published &&
               now-began>=250 && completed==1 && footer==1 && trainerReady(now) &&
               trainer.approved(check.baseline,prompt.baseline) &&
               check.same(command.area,pixels) && prompt.same(command.option,pixels) && focused(w) &&
               !exists(folder+L"inspect.stop") && !exists(folder+L"ac-test.start") && !exists(request) &&
               trainer.discardTimeout(number,frame,now-published,now-began)){
                check={};prompt={};command={};
                phase=Phase::Settle;until=now+Review::settleMs;
                LOGW("Inspection trainer discarded image=%u frame=%u step=%u reason=verify-timeout queuedMs=%llu verifyMs=%llu",
                     number,frame,trainer.next,began-published,now-began);
                return true;
            }
            const char* reason=nullptr;
            if(stale)reason="stale";
            else if(now-began>=250)reason="verify-timeout";
            else if(now-published>=Review::validMs)reason="ticket-timeout";
            else if(trainer.pending && !trainerReady(now))reason="trainer-state";
            else if(trainer.pending && !trainer.approved(check.baseline,prompt.baseline))reason="signature-or-row";
            else if(dialog(command.key) && (!dialogReady(command.key) ||
                     !highlighted(command.key,command.option,prompt.baseline)))reason="dialog";
            else if(!check.same(command.area,pixels,hud))reason=check.mapped?"area-changed":"area-map";
            else if(second && !prompt.same(sortie?Review::prompt:command.option,pixels,hud))
                reason=prompt.mapped?"option-changed":"option-map";
            const bool same=!reason;
            check={};
            prompt={};
            if(trainer.pending){
                if(!reason && !focused(w))reason="focus";
                if(!reason && exists(folder+L"inspect.stop"))reason="stop";
                if(!reason && exists(folder+L"ac-test.start"))reason="start";
                if(!reason && exists(request))reason="request";
                if(reason){
                    LOGW("Inspection trainer stopped on stale or changed game image %u reason=%s queuedMs=%llu verifyMs=%llu",
                         number,reason,began-published,now-began);
                    return false;
                }
                const auto stepIndex=trainer.next;
                trainer.commit(number,frame);
                if(stepIndex && !send(w,Trainer::base+stepIndex)) return false;
                LOGI("Inspection accepted one step on frame %u stage=%u",frame,review.stage);
                phase=Phase::Settle;until=now+Review::settleMs;
                return true;
            }
            auto settle=Review::settleMs;
            if(same && focused(w)){
                review.commit(command.key);
                if(sortie){
                    if(!requestTest(w)) return false;
                    testRequestImage=number;
                    LOGI("AC TEST RB requested once, all further input locked");
                }else{
                    auto code=Review::stepCode(command.key);
                    if(!code || !send(w,code)) return false;
                    settle=review.settleAfterApproval(command.key);
                    if(command.key==Key::OperationTest || dialog(command.key)){
                        testRequestImage=number;
                        operationConfirmed=command.key==Key::TestDialog;
                        LOGI("AC TEST OPERATION reviewed step on image %u, next=%s",
                             number,review.allowed().data());
                    }
                }
                LOGI("Inspection accepted one step on frame %u stage=%u",frame,review.stage);
            }else LOGW("Inspection rejected stale or changed game image %u",frame);
            phase=Phase::Settle;until=now+settle;
            return true;
        }
        }
        return false;
    }
};
} // namespace ac6::inspect
