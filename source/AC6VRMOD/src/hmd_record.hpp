#pragma once
// Records a headset session by itself: what the eyes were shown, the HUD panel,
// and one line of state ten times a second. For the first real session, so that
// the user has to do it only once (docs/hmd_check.md).
//
// Off unless AC6VR_HMD_RECORD=1. Everything goes to one new folder beside the
// add-on: hmd-YYYYMMDD-HHMMSS-<pid>.
//   eye-<n>-L.jpg, eye-<n>-R.jpg   one pair, half size, cockpit and markers included
//   hud-<n>.jpg                    the separate HUD panel (black where it is clear)
//   menu-<n>.jpg                   the flat panel, while there is no stereo picture
//   images.tsv                     which image was taken when
//   session.tsv                    the state lines
//   eyes.tsv                       each eye's view angles and place, again only when they change
//
// Never more than two images in any one second, the rate of an AC TEST.
// The Present thread never waits: an image that finds no free buffer is counted
// and left out, and files are written by the system's thread pool.
#include "ac6_blit.h"
#include "log.h"
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace ac6::hmdrecord {
enum class Shot : uint8_t { left, right, hud, menu };

// When to take what. Milliseconds of any steady clock. Seconds 0, 1 and 2 of
// every four take a pair, second 3 the HUD panel; without stereo, one flat
// panel every two seconds.
class Cadence {
    std::array<uint64_t,2> taken{};  // the last two images, older first
    uint64_t origin{},pairAt{},hudSlot{},menuAt{};
    int64_t pairTime{};
    bool begun{};
    [[nodiscard]] bool room(uint64_t now,unsigned images) const noexcept {
        const uint64_t oldest=images==2?taken[1]:taken[0];
        return !oldest || now-oldest>=1000;
    }
    void note(uint64_t now) noexcept {taken[0]=taken[1];taken[1]=now;}
public:
    // `time` is the display time: the right eye follows its own left one only.
    [[nodiscard]] bool want(Shot shot,uint64_t now,int64_t time) noexcept {
        if(!now || time<=0) return false;
        if(!begun){begun=true;origin=now;}
        if(now<taken[1]) return false;
        const uint64_t slot=(now-origin)/1000;
        switch(shot){
        case Shot::left:
            if(slot%4==3 || (pairAt && now-pairAt<1000) || !room(now,2)) return false;
            pairAt=now;
            pairTime=time;
            // Both images count from here, whether the right one comes or not.
            note(now);note(now);
            return true;
        case Shot::right:
            if(!pairTime || pairTime!=time) return false;
            pairTime=0;
            taken[1]=now;  // drawn a little after the left one: the next second starts here
            return true;
        case Shot::hud:
            if(slot%4!=3 || hudSlot==slot+1 || !room(now,1)) return false;
            hudSlot=slot+1;
            note(now);
            return true;
        default:
            if((menuAt && now-menuAt<2000) || !room(now,1)) return false;
            menuAt=now;
            note(now);
            return true;
        }
    }
};

// One closed file from tightly packed or padded RGBA rows. 4:4:4, because the
// markers are thin red lines. Any thread.
inline bool writeJpeg(const wchar_t* path,const uint8_t* rgba,uint32_t w,uint32_t h,uint32_t pitch,float quality=.88f) noexcept {
    using Microsoft::WRL::ComPtr;
    const HRESULT com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    bool ok=false;
    try {
        std::vector<uint8_t> bgr(size_t(w)*h*3);
        for(uint32_t y=0;y<h;++y){
            const uint8_t* s=rgba+size_t(y)*pitch;
            uint8_t* d=bgr.data()+size_t(y)*w*3;
            for(uint32_t x=0;x<w;++x,s+=4,d+=3){d[0]=s[2];d[1]=s[1];d[2]=s[0];}
        }
        ComPtr<IWICImagingFactory> factory;
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapEncoder> encoder;
        ComPtr<IWICBitmapFrameEncode> frame;
        ComPtr<IPropertyBag2> bag;
        WICPixelFormatGUID format=GUID_WICPixelFormat24bppBGR;
        ok=SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))) &&
           SUCCEEDED(factory->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(path,GENERIC_WRITE)) &&
           SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatJpeg,nullptr,&encoder)) &&
           SUCCEEDED(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache)) &&
           SUCCEEDED(encoder->CreateNewFrame(&frame,&bag));
        if(ok){
            wchar_t name[]=L"ImageQuality",chroma[]=L"JpegYCrCbSubsampling";
            PROPBAG2 option[2]{};
            VARIANT value[2]{};
            option[0].pstrName=name;value[0].vt=VT_R4;value[0].fltVal=quality;
            option[1].pstrName=chroma;value[1].vt=VT_UI1;value[1].bVal=WICJpegYCrCbSubsampling444;
            ok=SUCCEEDED(bag->Write(2,option,value)) && SUCCEEDED(frame->Initialize(bag.Get())) &&
               SUCCEEDED(frame->SetSize(w,h)) && SUCCEEDED(frame->SetPixelFormat(&format)) &&
               format==GUID_WICPixelFormat24bppBGR &&
               SUCCEEDED(frame->WritePixels(h,w*3,UINT(bgr.size()),bgr.data())) &&
               SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
        }
    } catch(...) {ok=false;}
    if(SUCCEEDED(com)) CoUninitialize();
    return ok;
}

// When a state line is due, ten times a second, and how even the frames since the last one were.
class Pace {
    uint64_t rowAt{};
    int64_t frequency{},lastFrame{};
    double longest{},longestRow{};
    unsigned count{},countRow{};
public:
    [[nodiscard]] bool due(uint64_t now) noexcept {
        LARGE_INTEGER t{};
        QueryPerformanceCounter(&t);
        if(!frequency){LARGE_INTEGER f{};QueryPerformanceFrequency(&f);frequency=f.QuadPart;}
        if(lastFrame && frequency>0) longest=std::max(longest,1000.*double(t.QuadPart-lastFrame)/double(frequency));
        lastFrame=t.QuadPart;
        ++count;
        if(rowAt && now-rowAt<100) return false;
        rowAt=now;
        longestRow=longest;countRow=count;
        longest=0;count=0;
        return true;
    }
    // Of the frames since the row before this one: how many, and the longest gap between two in ms.
    [[nodiscard]] unsigned frames() const noexcept {return countRow;}
    [[nodiscard]] double slowest() const noexcept {return longestRow;}
};

class Recorder {
    static constexpr size_t kSlots=4;
    static constexpr DXGI_FORMAT kFormat=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    enum class Use : uint8_t { free, gpu, writing };
    struct Slot {
        std::atomic<Use> use{Use::free};
        Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
        Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator;
        Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list;
        uint8_t* data{};
        uint64_t bytes{},ticket{};
        uint32_t width{},height{},pitch{};
        bool panel{};
        float quality{.88f};
        std::wstring path;
        Recorder* owner{};
    };
    std::array<Slot,kSlots> slots;
    struct Small {Microsoft::WRL::ComPtr<ID3D12Resource> texture;uint32_t width{},height{};};
    std::array<Small,2> halves;  // eyes, panel
    // One each: a blitter keeps full-size staging copies for one source size.
    std::array<ervr::Dx12Blitter,2> blit;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence;
    uint64_t ticket{};
    std::wstring folder;
    Cadence cadence;
    unsigned pairs{},panels{},menus{},skipped{};
    std::atomic<unsigned> written{},failed{};
    bool open{},broken{};
    // Text files. `pending` belongs to the Present thread, `moving` to the worker while `busy`.
    struct Text {std::wstring path;std::string pending,moving;std::atomic<bool> busy{};};
    Text images,states,views,hands;
    int64_t handTime{};
    unsigned handLines{};
    std::array<float,8> angles{};  // of the last line in eyes.tsv
    unsigned viewLines{};
    uint64_t flushAt{};
    Pace pace;
    unsigned rows{};

    static std::string number(double v){char b[32];std::snprintf(b,sizeof b,v>=100||v<=-100?"%.8g":"%.5g",v);return b;}   // places are in metres, some missions lie 5 km from the origin
    static void append(Text& t) noexcept {
        HANDLE h=CreateFileW(t.path.c_str(),FILE_APPEND_DATA,FILE_SHARE_READ,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(h!=INVALID_HANDLE_VALUE){
            DWORD n=0;
            WriteFile(h,t.moving.data(),DWORD(t.moving.size()),&n,nullptr);
            CloseHandle(h);
        }
        t.moving.clear();
        t.busy.store(false,std::memory_order_release);
    }
    static void CALLBACK textWork(PTP_CALLBACK_INSTANCE,void* p) noexcept {append(*static_cast<Text*>(p));}
    static void push(Text& t) noexcept {
        if(t.pending.empty() || t.busy.load(std::memory_order_acquire)) return;
        t.moving.swap(t.pending);
        t.busy.store(true,std::memory_order_release);
        if(!TrySubmitThreadpoolCallback(textWork,&t,nullptr)) append(t);
    }
    static void CALLBACK imageWork(PTP_CALLBACK_INSTANCE instance,void* p) noexcept {
        CallbackMayRunLong(instance);
        auto& s=*static_cast<Slot*>(p);
        auto& to=writeJpeg(s.path.c_str(),s.data,s.width,s.height,s.pitch,s.quality)?s.owner->written:s.owner->failed;
        to.fetch_add(1,std::memory_order_relaxed);
        s.use.store(Use::free,std::memory_order_release);
    }
    // The buffer in the CPU's memory that a picture is read back into, and the list that copies it there.
    static bool room(ID3D12Device* device,Slot& s,uint64_t need){
        if(!s.list){
            if(FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&s.allocator))) ||
               FAILED(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,s.allocator.Get(),nullptr,IID_PPV_ARGS(&s.list))) ||
               FAILED(s.list->Close())){s.list.Reset();return false;}
        }
        if(s.bytes<need){
            D3D12_RESOURCE_DESC d{};
            D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
            d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
            d.Width=need;d.Height=d.DepthOrArraySize=d.MipLevels=1;
            d.SampleDesc.Count=1;
            d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            s.buffer.Reset();s.data=nullptr;s.bytes=0;
            void* p=nullptr;
            if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,
                                                     nullptr,IID_PPV_ARGS(&s.buffer))) || FAILED(s.buffer->Map(0,nullptr,&p))) return false;
            s.data=static_cast<uint8_t*>(p);
            s.bytes=need;
        }
        return true;
    }
    // `t` (in the common state) into the slot's buffer and, once the GPU is done, into the file `name`.
    bool fetch(ID3D12CommandQueue* queue,Slot& s,ID3D12Resource* t,uint32_t w,uint32_t h,bool panel,const std::wstring& name){
        if(FAILED(s.allocator->Reset()) || FAILED(s.list->Reset(s.allocator.Get(),nullptr))) return false;
        D3D12_RESOURCE_BARRIER b{};
        b.Transition={t,0,D3D12_RESOURCE_STATE_PRESENT,D3D12_RESOURCE_STATE_COPY_SOURCE};
        s.list->ResourceBarrier(1,&b);
        D3D12_TEXTURE_COPY_LOCATION to{},of{};
        to.pResource=s.buffer.Get();
        to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        to.PlacedFootprint.Footprint={kFormat,w,h,1,s.pitch};
        of.pResource=t;
        s.list->CopyTextureRegion(&to,0,0,0,&of,nullptr);
        std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
        s.list->ResourceBarrier(1,&b);
        if(FAILED(s.list->Close())) return false;
        ID3D12CommandList* job[]={s.list.Get()};
        queue->ExecuteCommandLists(1,job);
        s.ticket=++ticket;
        s.path=folder+name;
        s.owner=this;
        s.panel=panel;
        s.use.store(Use::gpu,std::memory_order_release);  // from here the buffer waits for the fence
        if(FAILED(queue->Signal(fence.Get(),ticket))){broken=true;return false;}
        return true;
    }
    void collect() noexcept {
        if(!fence) return;
        const uint64_t done=fence->GetCompletedValue();
        for(auto& s:slots) if(s.use.load(std::memory_order_acquire)==Use::gpu && done!=UINT64_MAX && done>=s.ticket){
            s.use.store(Use::writing,std::memory_order_release);
            if(!TrySubmitThreadpoolCallback(imageWork,&s,nullptr)){
                failed.fetch_add(1,std::memory_order_relaxed);
                s.use.store(Use::free,std::memory_order_release);
            }
        }
    }
    bool prepare(ID3D12Device* device,Slot& s,Small& t,uint32_t w,uint32_t h){
        const uint32_t pitch=(w*4+255)&~255u;
        const uint64_t need=uint64_t(pitch)*h;
        D3D12_RESOURCE_DESC d{};
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        if(!fence && FAILED(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)))) return false;
        if(!t.texture || t.width!=w || t.height!=h){
            // The old one may still be in use by the GPU. Leave the resize to a moment when nothing is.
            for(auto& other:slots) if(other.use.load(std::memory_order_acquire)==Use::gpu) return false;
            d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            d.Width=w;d.Height=h;d.Format=kFormat;
            d.DepthOrArraySize=d.MipLevels=1;
            d.SampleDesc.Count=1;
            d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            t.texture.Reset();
            if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_PRESENT,
                                                     nullptr,IID_PPV_ARGS(&t.texture)))) return false;
            t.width=w;t.height=h;
        }
        if(!room(device,s,need)) return false;
        s.width=w;s.height=h;s.pitch=pitch;
        return true;
    }
    bool send(ID3D12CommandQueue* queue,ID3D12Resource* src,D3D12_RESOURCE_STATES state,bool panel,const std::wstring& name){
        Slot* s=nullptr;
        unsigned flying=0;
        for(auto& each:slots){
            const auto use=each.use.load(std::memory_order_acquire);
            if(use==Use::free) s=&each;
            else if(use==Use::gpu && each.panel==panel) ++flying;
        }
        Microsoft::WRL::ComPtr<ID3D12Device> device;
        // The blitter waits for the GPU when its three lists are all in use. Never let it come to that.
        if(!s || flying>=3 || FAILED(queue->GetDevice(IID_PPV_ARGS(&device)))) return false;
        const auto from=src->GetDesc();
        auto& t=halves[panel];
        // Exactly half: the sampler then averages four source pixels, so thin lines survive.
        const uint32_t w=uint32_t(from.Width/2),h=from.Height/2;
        if(from.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || !w || !h || !prepare(device.Get(),*s,t,w,h) ||
           !blit[panel].Ensure(device.Get())) return false;
        ervr::BlitParams bp;
        bp.dstFormat=kFormat;
        bp.linearizeSrc=ervr::Dx12Blitter::StorageIsGammaEncoded(from.Format);
        if(!blit[panel].Copy(queue,src,state,t.texture.Get(),D3D12_RESOURCE_STATE_PRESENT,bp)) return false;
        return fetch(queue,*s,t.texture.Get(),w,h,panel,name);
    }
public:
    static bool requested() noexcept {
        wchar_t v[2]{};
        return GetEnvironmentVariableW(L"AC6VR_HMD_RECORD",v,2)==1 && v[0]==L'1';
    }
    [[nodiscard]] bool active() const noexcept {return open && !broken;}
    [[nodiscard]] const std::wstring& directory() const noexcept {return folder;}
    // `base` ends with a backslash. `header`: the names of the columns after `ms`.
    bool start(const std::wstring& base,const char* header,const wchar_t* prefix=L"hmd") noexcept {
        if(open) return true;
        try {
            SYSTEMTIME t{};
            GetLocalTime(&t);
            wchar_t name[64]{};
            swprintf_s(name,L"%ls-%04u%02u%02u-%02u%02u%02u-%lu",prefix,t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,GetCurrentProcessId());
            if(!CreateDirectoryW((base+name).c_str(),nullptr)){LOGW("Headset record: no folder");return false;}
            folder=base+name+L"\\";
            images.path=folder+L"images.tsv";
            states.path=folder+L"session.tsv";
            views.path=folder+L"eyes.tsv";
            hands.path=folder+L"hands.tsv";
            images.pending="ms\tfile\tdisplay_time\n";
            states.pending=std::string("ms\t")+header+"\n";
            views.pending="ms\teye\tleft\tright\tup\tdown\tx\ty\tz\tqx\tqy\tqz\tqw\n";
            open=true;
            LOGI("Headset record: %ls",name);
        } catch(...) {open=false;}
        return open;
    }
    // Present thread, after the picture is drawn and before the runtime gets it back.
    void image(ID3D12CommandQueue* queue,ID3D12Resource* src,D3D12_RESOURCE_STATES state,Shot shot,uint64_t now,int64_t time) noexcept {
        if(!active() || !queue || !src || !cadence.want(shot,now,time)) return;
        try {
            collect();
            const bool left=shot==Shot::left,panel=shot==Shot::hud || shot==Shot::menu;
            const unsigned index=shot==Shot::hud?++panels:shot==Shot::menu?++menus:left?++pairs:pairs;
            char name[32]{};
            std::snprintf(name,sizeof name,shot==Shot::hud?"hud-%04u.jpg":shot==Shot::menu?"menu-%04u.jpg":left?"eye-%04u-L.jpg":"eye-%04u-R.jpg",index);
            if(!send(queue,src,state,panel,std::wstring(name,name+std::char_traits<char>::length(name)))){++skipped;return;}
            char line[96]{};
            std::snprintf(line,sizeof line,"%llu\t%s\t%lld\n",static_cast<unsigned long long>(now),name,static_cast<long long>(time));
            images.pending+=line;
        } catch(...) {++skipped;}
    }
    // A picture that is already as small as it should be (report_ring.hpp), in the common state and kFormat. False: no
    // buffer is free just now, ask again later. The texture may be drawn over by later work of the same queue.
    [[nodiscard]] bool keep(ID3D12CommandQueue* queue,ID3D12Resource* t,const char* name,uint64_t now,int64_t time) noexcept {
        if(!active() || !queue || !t) return false;
        try {
            collect();
            Slot* s=nullptr;
            for(auto& each:slots) if(each.use.load(std::memory_order_acquire)==Use::free) s=&each;
            Microsoft::WRL::ComPtr<ID3D12Device> device;
            if(!s || FAILED(queue->GetDevice(IID_PPV_ARGS(&device)))) return false;
            const auto d=t->GetDesc();
            const uint32_t w=uint32_t(d.Width),h=d.Height,pitch=(w*4+255)&~255u;
            if(d.Format!=kFormat || (!fence && FAILED(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)))) ||
               !room(device.Get(),*s,uint64_t(pitch)*h)) return false;
            s->width=w;s->height=h;s->pitch=pitch;s->quality=.8f;  // some hundred of them go into one zip
            if(!fetch(queue,*s,t,w,h,false,std::wstring(name,name+std::char_traits<char>::length(name)))) return false;
            char line[96]{};
            std::snprintf(line,sizeof line,"%llu\t%s\t%lld\n",static_cast<unsigned long long>(now),name,static_cast<long long>(time));
            images.pending+=line;
            return true;
        } catch(...) {return false;}
    }
    // Present thread, once a frame. True when a state line is due: then call row().
    [[nodiscard]] bool frame(uint64_t now) noexcept {
        if(!active()) return false;
        collect();
        if(now-flushAt>=250){flushAt=now;   // a real headset run ends without the device teardown: this much may be lost
            push(images);push(states);push(views);push(hands);}
        return pace.due(now);
    }
    // Of the frames since the row before this one: how many, and the longest gap between two in ms.
    [[nodiscard]] unsigned frames() const noexcept {return pace.frames();}
    [[nodiscard]] double slowest() const noexcept {return pace.slowest();}
    void row(uint64_t now,const std::string& columns) noexcept {
        if(!active() || rows>=72000) return;  // two hours
        try {
            states.pending+=std::to_string(now)+'\t'+columns+'\n';
            ++rows;
        } catch(...) {}
    }
    // Both hands of a frame (hand_line.hpp), once for each time of a picture. The file is there from the first hand on.
    [[nodiscard]] bool wantsHands(int64_t time) const noexcept {return active() && time && time!=handTime && handLines<1300000;}  // four hours at 90 Hz
    void hand(uint64_t now,int64_t time,const char* header,const std::string& columns) noexcept {
        if(!wantsHands(time)) return;
        try {
            if(!handLines) hands.pending=std::string("ms\t")+header+"\n";
            hands.pending+=std::to_string(now)+'\t'+columns+'\n';
            handTime=time;
            ++handLines;
        } catch(...) {}
    }
    // The headset's own angles (XrView, radians), left eye first. What the mock uses must match a real one.
    template<class View> void eyes(uint64_t now,const View& left,const View& right) noexcept {
        if(!active() || viewLines>=64) return;
        const auto& l=left.fov;const auto& r=right.fov;
        const std::array<float,8> next{l.angleLeft,l.angleRight,l.angleUp,l.angleDown,r.angleLeft,r.angleRight,r.angleUp,r.angleDown};
        if(viewLines && std::equal(next.begin(),next.end(),angles.begin(),[](float a,float b){const float d=a-b;return d<1e-4f && d>-1e-4f;})) return;
        try {
            for(int i=0;i<2;++i){
                const auto& v=i?right:left;
                char line[256]{};
                std::snprintf(line,sizeof line,"%llu\t%c\t%.7g\t%.7g\t%.7g\t%.7g\t%.7g\t%.7g\t%.7g\t%.7g\t%.7g\t%.7g\t%.7g\n",
                    static_cast<unsigned long long>(now),i?'R':'L',v.fov.angleLeft,v.fov.angleRight,v.fov.angleUp,v.fov.angleDown,
                    v.pose.position.x,v.pose.position.y,v.pose.position.z,
                    v.pose.orientation.x,v.pose.orientation.y,v.pose.orientation.z,v.pose.orientation.w);
                views.pending+=line;
                ++viewLines;
            }
            angles=next;
            LOGI("Headset eyes: L %.4f %.4f %.4f %.4f  R %.4f %.4f %.4f %.4f",next[0],next[1],next[2],next[3],next[4],next[5],next[6],next[7]);
        } catch(...) {}
    }
    // Builds the columns of a row: tabs between, five significant digits.
    class Line {
        std::string text;
        void gap(){if(!text.empty()) text+='\t';}
    public:
        Line& add(double v){gap();text+=number(v);return *this;}
        Line& whole(long long v){gap();text+=std::to_string(v);return *this;}
        Line& word(const char* v){gap();text+=v && *v?v:"-";return *this;}
        template<class V> Line& vec(const V& v){return add(v.x).add(v.y).add(v.z);}
        Line& none(int n){while(n-->0) word("-");return *this;}
        [[nodiscard]] const std::string& str() const noexcept {return text;}
    };
    // Present thread, after the last image: true once everything is on the disk, close() then waits for nothing.
    [[nodiscard]] bool settled() noexcept {
        if(!open) return true;
        collect();
        push(images);push(states);push(views);push(hands);
        for(auto& s:slots) if(s.use.load(std::memory_order_acquire)!=Use::free) return false;
        for(auto* t:{&images,&states,&views,&hands}) if(t->busy.load(std::memory_order_acquire) || !t->pending.empty()) return false;
        return true;
    }
    // Device teardown. Waits for the GPU at most a second, for the writers at most three.
    void close() noexcept {
        if(!open) return;
        for(int i=0;i<100;++i){
            collect();
            bool waiting=false;
            for(auto& s:slots) waiting|=s.use.load(std::memory_order_acquire)==Use::gpu;
            if(!waiting) break;
            Sleep(10);
        }
        push(images);push(states);push(views);push(hands);
        const auto idle=[&]{
            for(auto& s:slots) if(s.use.load(std::memory_order_acquire)!=Use::free) return false;
            return !images.busy.load(std::memory_order_acquire) && !states.busy.load(std::memory_order_acquire) &&
                   !views.busy.load(std::memory_order_acquire) && !hands.busy.load(std::memory_order_acquire);
        };
        for(int i=0;i<300 && !idle();++i) Sleep(10);
        if(idle()){push(images);push(states);push(views);push(hands);}
        for(int i=0;i<100 && !idle();++i) Sleep(10);
        LOGI("Headset record: closed pairs=%u hud=%u menu=%u written=%u failed=%u skipped=%u rows=%u hands=%u",
             pairs,panels,menus,written.load(),failed.load(),skipped,rows,handLines);
        open=false;
        if(!idle()) return;  // a writer still holds its buffer: leave it all to the process
        for(auto& b:blit) b.Release();
        for(auto& s:slots){s.buffer.Reset();s.list.Reset();s.allocator.Reset();s.data=nullptr;s.bytes=0;}
        for(auto& t:halves) t={};
        fence.Reset();
    }
    struct Totals {unsigned pairs,hud,menus,written,failed,skipped,rows;};
    [[nodiscard]] Totals totals() const noexcept {return {pairs,panels,menus,written.load(),failed.load(),skipped,rows};}
};
}  // namespace ac6::hmdrecord
