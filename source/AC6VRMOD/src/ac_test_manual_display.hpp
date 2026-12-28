#pragma once
#include "ac_test_display.hpp"
#include "garage_inspect.hpp"
#include <fstream>

namespace ac6::actest {
// Called only by the manual path. No input, replay, XR or window control.
struct ManualDisplay {
    static constexpr unsigned width=640,height=360,interval=600,limit=500;
    static constexpr unsigned followMs=180000,followInterval=800,followLimit=225;
    uint64_t until{};
    unsigned atStart{};
    struct Ticket { uint64_t time{};unsigned index{},frame{}; };
    std::array<Ticket,64> history{};
    Microsoft::WRL::ComPtr<ID3D12Resource> thumb;
    ervr::Dx12Blitter blit;
    std::wstring stem;
    uint64_t poll{},next{},sampled{};
    int64_t sampleQpc{};
    unsigned index{},sampleFrame{},originFrame{};
    uint64_t originMs{};
    bool reached{},busy{},stopped{};

    bool capture(const ervr::Dx12Frame& f){
        if(!f.device || !f.backBuffer || !f.queue || f.queue->GetDesc().Type!=D3D12_COMMAND_LIST_TYPE_DIRECT)
            return false;
        if(!thumb){
            D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
            D3D12_RESOURCE_DESC d{};
            d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            d.Width=width;d.Height=height;
            d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;
            d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
            d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            if(!blit.Ensure(f.device) || FAILED(f.device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,
                &d,D3D12_RESOURCE_STATE_PRESENT,nullptr,IID_PPV_ARGS(&thumb)))) return false;
        }
        ervr::BlitParams bp;
        bp.dstFormat=DXGI_FORMAT_R8G8B8A8_UNORM;
        return blit.Copy(f.queue,f.backBuffer,D3D12_RESOURCE_STATE_PRESENT,thumb.Get(),
                         D3D12_RESOURCE_STATE_PRESENT,bp) &&
               ervr::Dx12DumpBackbuffer(f.queue,thumb.Get(),(stem+L".ppm").c_str());
    }
    void publish(const std::wstring& dir,uint64_t now){
        // Dx12DumpBackbuffer writes asynchronously. Do not publish a ticket
        // until the writer has closed the complete, unpadded P6 file.
        auto h=CreateFileW((stem+L".ppm").c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,0,nullptr);
        if(h==INVALID_HANDLE_VALUE) return;
        LARGE_INTEGER size{};
        bool ok=GetFileSizeEx(h,&size) && size.QuadPart==3ull*width*height+sizeof("P6\n640 360\n255\n")-1;
        CloseHandle(h);
        busy=false;
        if(!ok){LOGW("AC TEST manual incomplete preview %u",index);return;}
        auto tmp=stem+L".tmp";
        std::ofstream meta(tmp.c_str(),std::ios::binary);
        meta<<sampleFrame<<'\n'<<now<<'\n'<<sampleQpc<<'\n'<<sampled<<'\n';
        meta.close();
        if(meta && MoveFileW(tmp.c_str(),(stem+L".txt").c_str())){
            history[index%history.size()]={now,index,sampleFrame};
            std::ofstream log((dir+L"manual-frames.tsv").c_str(),std::ios::app);
            log.seekp(0,std::ios::end);
            if(log.tellp()==0) log<<"frame\tms\timage\tcoreFrame\tclockMs\tqpc\tticket\n";
            log<<sampleFrame-originFrame<<'\t'<<sampled-originMs<<'\t'<<index<<'\t'
               <<sampleFrame<<'\t'<<sampled<<'\t'<<sampleQpc<<'\t'<<now<<'\n';
        }
    }
    bool request(const std::wstring& dir,uint64_t now){
        auto path=dir+L"ac-test.start";
        if(!regular(path)) return false;
        auto used=path+L".used";
        std::ifstream input(path.c_str(),std::ios::binary);
        if(!input) return false;
        char bytes[32]{};input.read(bytes,sizeof(bytes));
        auto count=input.gcount();
        if(!count) return false; // sender may still be writing
        bool complete=input.eof() && !input.bad();
        input.close();
        for(const auto& t:history){
            if(!complete || !t.time || now<t.time || now-t.time>=inspect::Review::validMs ||
               !inspect::Review::matchesStart({bytes,size_t(count)},t.time)) continue;
            if(regular(dir+L"inspect.stop") || !MoveFileW(path.c_str(),used.c_str())) return false;
            LOGI("AC TEST manual recording accepted image=%u frame=%u",t.index,t.frame);
            return true;
        }
        if(MoveFileW(path.c_str(),(path+L".rejected-"+std::to_wstring(now)).c_str()))
            LOGW("AC TEST manual stale or invalid image ticket");
        return false;
    }
    void tick(const std::wstring& dir,bool keep,const ervr::Dx12Frame& f,
              unsigned frame,int64_t qpc,uint64_t now,uint64_t seen,bool& accepted,bool separating,
              bool focused=true,bool ready=true){
        if(stopped || !seen || dir.empty()) return;
        if(!reached){
            if(!keep || !dedicated(dir)) return;
            reached=true;originFrame=frame;originMs=seen;
            LOGI("AC TEST manual game previews started frame=%u ms=%llu",frame,now);
        }
        if(keep && now<poll) return;
        poll=now+75;
        if(!keep || regular(dir+L"inspect.stop")){
            stopped=true;
            return;
        }
        if(focused && ready && !accepted && !until && request(dir,now)){
            accepted=true;
            until=now+followMs;atStart=index;next=now+followInterval;
            std::ofstream log((dir+L"manual-window.tsv").c_str(),std::ios::binary);
            log<<"frame\tstartMs\tendMs\tstartClockMs\tendClockMs\tfirstImage\tlimit\n"
               <<frame-originFrame<<'\t'<<now-originMs<<'\t'<<until-originMs<<'\t'
               <<now<<'\t'<<until<<'\t'<<atStart+1<<'\t'<<followLimit<<'\n';
            LOGI("AC TEST manual preview window start=%llu end=%llu interval=%u limit=%u",now,until,followInterval,followLimit);
            return;
        }
        if(busy){
            publish(dir,now);
            if(busy && now-sampled>6500){stopped=true;LOGW("AC TEST manual preview timeout");}
            return;
        }
        // Let an in-flight dump publish before ending. Never queue another
        // during HUD separation or catch up with a burst after a missed frame.
        if(until && (now>=until || index-atStart>=followLimit)){
            stopped=true;
            LOGI("AC TEST manual previews finished ms=%llu frames=%u",now,index-atStart);
            return;
        }
        if(!focused || separating || now<next || (!until && index>=limit) || !frame || qpc<=0) return;
        next=now+(until?followInterval:interval);
        wchar_t name[32]{};
        swprintf_s(name,L"manual-%04u",++index);
        stem=dir+name;
        if(regular(stem+L".ppm") || regular(stem+L".txt") || !capture(f)){
            stopped=true;LOGW("AC TEST manual preview unavailable");return;
        }
        sampled=now;sampleFrame=frame;sampleQpc=qpc;busy=true;
    }
};
} // namespace ac6::actest
