#pragma once
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include <mutex>
#include "hud_delta_retirement.hpp"
#include "reticle_layer.hpp"
#include "gauge_runs.hpp"

// Offline diagnostics ONLY. Full black capture RT, never the game surface.
// No draw/replay, RTV rebind, resource capture to disk or blocking wait.
namespace huddelta {
using Microsoft::WRL::ComPtr;
enum class Mode {pair,group,distanceProbe,gaugeText,gaugeBands};
inline constexpr unsigned firstRank(Mode mode){return mode==Mode::gaugeBands?23u:mode==Mode::gaugeText?31u:mode==Mode::distanceProbe?110u:94u;}
// AC TEST only. Sparse private black changes for ranks 110 and 111, distinct from
// lock and live markers. Black cannot prove a transparent underlay, so
// retain both values for analysis and never authorize HUD suppression.
struct GlyphChanges {
    struct Pixel {uint32_t index,before,after;};
    std::array<Pixel,4096> cells{};
    unsigned size{};
    bool overflow{};
    void note(unsigned i,uint32_t b,uint32_t c){
        if(b==c)return;
        if(size==cells.size() || (size && cells[size-1].index>=i)){overflow=true;return;}
        cells[size++]={i,b,c};
    }
    bool complete(unsigned expected)const{return size && size==expected && !overflow;}
};
// Optional AC TEST gauge diagnosis. Keep every changed location once
// across both command boundaries and backgrounds, including prior ink.
struct GaugePixels {
    struct Pixel {uint32_t index,a,b,c,wa,wb,wc;};
    std::array<Pixel,8192> cells{};
    unsigned size{},counts[4]{};
    bool overflow{};
    void note(unsigned index,uint32_t a,uint32_t b,uint32_t c,uint32_t wa,uint32_t wb,uint32_t wc){
        if(a==b && b==c && wa==wb && wb==wc)return;
        if(size==cells.size() || (size && cells[size-1].index>=index)){overflow=true;return;}
        cells[size++]={index,a,b,c,wa,wb,wc};
        counts[0]+=a!=b;counts[1]+=wa!=wb;
        counts[2]+=b!=c;counts[3]+=wb!=wc;
    }
};
// Optional AC TEST mode 5 only. Ordered sparse deltas on both private
// surfaces for #23..30, or #23..32 using a single interval for #23..25.
// In either case the ninth boundary closes the sample without contributing ink.
struct GaugeStages {
    struct Event {uint32_t index,rank,black,nextBlack,white,nextWhite;};
    std::array<Event,65536> events{};
    unsigned size{},counts[8]{};
    uint32_t nonempty[18]{};
    bool overflow{},joint{};
    unsigned boundary(unsigned i)const{
        constexpr unsigned ranks[]{23,26,27,28,29,30,31,32,33};
        return i<9?(joint?ranks[i]:23+i):0;
    }
    void note(unsigned index,const unsigned char* p,size_t plane){
        if(overflow)return;
        uint32_t black=0,white=0;
        for(unsigned j=0;j<9;++j){
            uint32_t current,lit;
            std::memcpy(&current,p+plane*j,4);
            std::memcpy(&lit,p+plane*(9+j),4);
            nonempty[j]|=current;nonempty[9+j]|=lit;
            if(j && (black!=current || white!=lit)){
                if(size==events.size()){overflow=true;return;}
                events[size++]={index,boundary(j-1),black,current,white,lit};
                ++counts[j-1];
            }
            black=current;white=lit;
        }
    }
    bool complete()const{
        return size && !overflow && std::all_of(std::begin(nonempty),std::end(nonempty),[](auto p){return p!=0;});
    }
};
inline bool gaugeDirect(unsigned rank){return rank==24 || rank==25 || rank==29 || rank==30;}
struct Draw {
    unsigned epoch{},ordinal{},count{},instances{};
    uint64_t recording{},target{};
    bool directIndexed{},passClosed{},noBundle{},otherBound{},privateSource{},singleRT{};
    int depth=-1,stencil=-1,writeMask=-1;
    bool acceptsStage(unsigned expected,bool joint=false)const{
        if(joint && expected>=32)return accepts(expected,Mode::gaugeText);
        if(joint && (expected==24 || expected==25))return false;
        const bool direct=gaugeDirect(expected);
        return epoch && recording && target && ordinal==expected && expected>=23 && expected<=31 &&
               instances==1 && count==(direct?6u:expected==26 || expected==27?12u:30u) &&
               directIndexed==!direct && passClosed && noBundle && otherBound &&
               privateSource && singleRT && depth==0 && stencil==0 && writeMask==15;
    }
    bool accepts(unsigned expected,Mode mode=Mode::pair,bool tail=false) const{
        return epoch && recording && target && ordinal==expected &&
              (mode==Mode::gaugeBands?
               (instances==1 && (expected==23 || expected==28 || expected==31) && count==30):
               mode==Mode::gaugeText?
               (instances==1 && (((expected==31 || expected==32) && count==30) || (expected==33 && count==312))):
               mode==Mode::distanceProbe?
               (instances==1 && ((expected==110 && count==114) || (expected==111 && count==24) ||
                                 (expected==112 && count==102) || (tail && expected==113 && count==60))):
               ((expected==94 && count==684 && instances==1) ||
               (expected==95 && count==750 && instances==1) ||
               (expected==96 && count==30 && instances==4) ||
               (expected==97 && count==30 && instances==1))) &&
              directIndexed && passClosed && noBundle && otherBound &&
              privateSource && singleRT && depth==0 && stencil==0 && writeMask==15;
    }
};
struct Change {
    // Canonical byte sequence: one byte for every physical pixel in row
    // order, including unchanged pixels. No alignment padding or header.
    uint64_t mask=14695981039346656037ull;
    unsigned changed{},rgb{},alpha{},left{},top{},right{},bottom{};
    void note(uint32_t a,uint32_t b,unsigned x,unsigned y){
        const uint32_t diff=a^b;
        mask=(mask^uint64_t(diff!=0))*1099511628211ull;
        if(!diff)return;
        if(!changed){left=x;top=y;}
        ++changed;
        rgb+=bool(diff&0xffffffu);alpha+=bool(diff>>24);
        left=std::min(left,x);right=std::max(right,x+1);
        top=std::min(top,y);bottom=std::max(bottom,y+1);
    }
};
// Per-command occupied columns on either background. No crop or digit template.
struct GaugeColumns {
    std::array<uint32_t,60> bits{};
    void note(unsigned x){if(x<1920)bits[x/32]|=1u<<(x%32);}
    unsigned runs()const {
        unsigned count=0;
        bool last=false;
        for(unsigned x=0;x<1920;++x){
            bool lit=bool(bits[x/32]&(1u<<(x%32)));
            count+=lit && !last;last=lit;
        }
        return count;
    }
};
struct Report {
    unsigned frame{},epoch{},list{},width{},height{};
    Change first,second,whiteFirst,whiteSecond;
    // Optional boundary #113 minus #112. Aggregate only, never a transferable layer.
    Change black112,white112;
    unsigned union112{},overlap110{},overlap111{};
    // Group adjacent occupied rows. A single box could hide a gap between widgets.
    struct Band {unsigned left,top,right,bottom,count;};
    std::array<Band,32> rows112{};
    unsigned bands112{};
    bool overflow112{};
    void note112(unsigned x,unsigned y){
        if(overflow112)return;
        if(!bands112 || rows112[bands112-1].bottom<y){
            if(bands112==rows112.size()){overflow112=true;return;}
            rows112[bands112++]={x,y,x+1,y+1,0};
        }
        auto& area=rows112[bands112-1];
        area.left=std::min(area.left,x);area.right=std::max(area.right,x+1);
        area.bottom=y+1;++area.count;
    }
    GaugeColumns gauge[2]{};
    GaugeRuns bands[2]{};
    Mode mode=Mode::pair;
};
enum class Phase {idle,ready,before,witness,middle,tail,after,pending,done,rejected,discarding,quarantine};
// Rank 112 only. Record both before/after pairs for each changed location,
// including cases where only one background changed. No final HUD sampling.
struct CompassTrace {
    struct Cell {uint32_t index,before,after,whiteBefore,whiteAfter;};
    std::array<Cell,4096> cells{};
    unsigned size{},dark{},light{};
    bool overflow{};
    void note(unsigned index,uint32_t a,uint32_t b,uint32_t wa,uint32_t wb){
        if(a==b && wa==wb)return;
        if(size==cells.size() || (size && index<=cells[size-1].index)){overflow=true;return;}
        cells[size++]={index,a,b,wa,wb};
        dark+=a!=b;light+=wa!=wb;
    }
    bool complete(const Report& r)const{
        return r.mode==Mode::distanceProbe && size && !overflow && size==r.union112 &&
               dark==r.black112.changed && light==r.white112.changed &&
               cells[size-1].index<r.width*r.height;
    }
};
struct Resources {
    ComPtr<ID3D12Device> ownerDevice;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Resource> black,buffer,white;
    ComPtr<ID3D12Fence> fence;
};
class Once : private Resources {
    std::mutex mutex;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT64 plane{};
    uint64_t recording{},target{};
    Report report{};
    Retirement life;
    bool signaling=false,scanning=false;
    unsigned nextRow{};
    uint32_t nonempty[8]{};
    bool tail112{};
    bool dual{},waitingBlack{};
    GaugeStages* stages{};
    unsigned stageIndex{};
    Phase phase=Phase::idle;
    // Resource destruction can re-enter ReShade callbacks. Transfer references
    // under the state mutex but release them only after unlocking. Never touch
    // a possibly executing or re-executable recording on cancellation.
    struct Access {
        Once& self;
        Resources releaseAfterUnlock;
        std::unique_lock<std::mutex> lock;
        explicit Access(Once& s):self(s),lock(s.mutex){}
        ~Access(){
            if((self.phase==Phase::rejected || self.phase==Phase::done) &&
                    self.life.next()==Retirement::release)
                releaseAfterUnlock=std::move(static_cast<Resources&>(self));
        }
    };
    bool reject(){
        life.cancel();
        if(life.next()==Retirement::release)phase=Phase::rejected;
        else phase=life.next()==Retirement::quarantine?Phase::quarantine:Phase::discarding;
        return false;
    }
    void capture(ID3D12GraphicsCommandList* cmd,unsigned i){
        // Only called when the opposite private target is bound.
        auto resource=i<(stages?9u:tail112?4u:3u)?black.Get():white.Get();
        D3D12_RESOURCE_BARRIER b{};
        b.Transition={resource,0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};
        D3D12_TEXTURE_COPY_LOCATION src{},dst{};
        src.pResource=resource;src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource=buffer.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint=footprint;dst.PlacedFootprint.Offset=i*plane;
        cmd->ResourceBarrier(1,&b);
        cmd->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
        cmd->ResourceBarrier(1,&b);
    }
public:
    Once()=default;
    Once(const Once&)=delete;
    // Fallback only for an incorrectly torn-down host. Never release queued
    // D3D objects at process detach without proof. Normal owners poll to completion.
    ~Once(){
        if(life.next()!=Retirement::release){
            (void)ownerDevice.Detach();(void)queue.Detach();(void)fence.Detach();(void)buffer.Detach();(void)black.Detach();(void)white.Detach();
        }
    }
    // A late white callback keeps a private lease through validation. visit()
    // rechecks phase under the same mutex even if cancellation won the race.
    ComPtr<ID3D12Device> device(){
        std::lock_guard lock(mutex);return ownerDevice;
    }
    void cancel(){
        Access access(*this);
        if(phase!=Phase::done && phase!=Phase::rejected)reject();
    }
    bool released(){
        std::lock_guard lock(mutex);return !ownerDevice && !buffer && !black && !white && !queue && !fence;
    }
    bool verifiedDrain(){
        Access access(*this);
        if(signaling || scanning || !life.externallyDrained())return false;
        reject();return true;
    }
    // Reserve only within the existing capture. Validate owner at acquisition.
    // The caller must withhold analysis until the normal publication succeeds.
    bool prepare(ID3D12CommandQueue* q,ID3D12Resource* source,unsigned nextEpoch,
                 ID3D12Device* owner=nullptr,Mode mode=Mode::pair,bool includeWhite=false,
                 GaugeStages* stageSink=nullptr,UINT64 readbackBudget=18ull*8388608,bool capture112=false){
        ComPtr<ID3D12Device> dev;
        Access access(*this);
        if(capture112 && (!includeWhite || mode!=Mode::distanceProbe || stageSink))return false;
        if(stageSink && (mode!=Mode::gaugeBands || !includeWhite || stageSink->size || stageSink->overflow))return false;
        if(phase!=Phase::idle || !q || !nextEpoch || ((mode==Mode::gaugeText || mode==Mode::gaugeBands) && !includeWhite) ||
           (includeWhite && mode!=Mode::distanceProbe && mode!=Mode::gaugeText && mode!=Mode::gaugeBands) ||
           (mode!=Mode::pair && mode!=Mode::group && mode!=Mode::distanceProbe && mode!=Mode::gaugeText && mode!=Mode::gaugeBands) ||
           q->GetDesc().Type!=D3D12_COMMAND_LIST_TYPE_DIRECT) return false;
        D3D12_RESOURCE_DESC d{};
        if(source)d=source->GetDesc();
        else{
            d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            d.Width=1920;d.Height=1080;d.MipLevels=d.DepthOrArraySize=1;d.SampleDesc.Count=1;
            d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        }
        if(d.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || !d.Width || d.Width>1920 ||
           !d.Height || d.Height>1080 || d.MipLevels!=1 || d.DepthOrArraySize!=1 ||
           d.SampleDesc.Count!=1 || d.Format!=DXGI_FORMAT_R8G8B8A8_UNORM ||
           !(d.Flags&D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)) return reject();
        if(FAILED(q->GetDevice(IID_PPV_ARGS(&dev)))) return reject();
        UINT64 bytes=0;
        dev->GetCopyableFootprints(&d,0,1,0,&footprint,nullptr,nullptr,&bytes);
        if(!bytes || bytes>8388608 || footprint.Footprint.RowPitch<4*d.Width) return reject();
        plane=(bytes+511ull)&~511ull;
        D3D12_RESOURCE_DESC r{};r.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        r.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        dual=includeWhite;tail112=capture112;r.Width=plane*(stageSink?18:tail112?8:dual?6:3);
        // All transient allocations must succeed before the caller redirects
        // any HUD command. No extra queue, fence, signal or CPU wait.
        if(r.Width>readbackBudget)return reject();
        r.Height=r.DepthOrArraySize=r.MipLevels=1;r.SampleDesc.Count=1;
        D3D12_HEAP_PROPERTIES h{};h.Type=D3D12_HEAP_TYPE_READBACK;
        h.CreationNodeMask=h.VisibleNodeMask=1;
        if(FAILED(dev->CreateCommittedResource(&h,D3D12_HEAP_FLAG_NONE,&r,
                   D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&buffer))) ||
           FAILED(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)))) return reject();
        // Make a suppressed copy detectable without reusing a previous frame.
        void* raw=nullptr;D3D12_RANGE none{};
        if(FAILED(buffer->Map(0,&none,&raw)) || !raw)return reject();
        std::memset(raw,0,size_t(r.Width));buffer->Unmap(0,nullptr);
        stages=stageSink;
        queue=q;black=source;ownerDevice=owner?owner:dev.Get();
        report.epoch=nextEpoch;report.width=unsigned(d.Width);report.height=d.Height;report.mode=mode;
        phase=Phase::ready;return true;
    }
    // White source before bind(white), black source after bind(white).
    // Neither path rebinds or replays a draw. A unique recording
    // token belongs to one command-list lifetime between resets, not a pointer.
    bool visit(ID3D12GraphicsCommandList* cmd,ID3D12Resource* source,const Draw& x,bool beforeWhite=false){
        Access access(*this);
        if(phase!=Phase::ready && phase!=Phase::before && phase!=Phase::witness && phase!=Phase::middle && phase!=Phase::tail)return false;
        if(x.epoch!=report.epoch)return phase==Phase::ready?false:reject();
        const auto start=firstRank(report.mode);
        if(phase==Phase::ready && x.ordinal!=start)return false;
        if(recording && (recording!=x.recording || target!=x.target))return reject();
        if(beforeWhite!=bool(dual && !waitingBlack))return reject();
        auto& current=beforeWhite?white:black;
        auto& opposite=beforeWhite?black:white;
        const bool group=report.mode==Mode::group;
        const unsigned index=phase==Phase::ready?0:phase==Phase::before?1:phase==Phase::witness?2:(group || phase==Phase::tail)?3:2;
        constexpr unsigned boundaries[]{23,28,31};
        const unsigned expected=stages?stages->boundary(stageIndex):report.mode==Mode::gaugeBands?boundaries[index]:start+index;
        if(!cmd || !source || source==opposite.Get() || (current && source!=current.Get()) || cmd->GetType()!=D3D12_COMMAND_LIST_TYPE_DIRECT ||
           (stages?!x.acceptsStage(expected,stages->joint):!x.accepts(expected,report.mode,tail112)))return reject();
        if(!current){
            auto d=source->GetDesc();
            if(d.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.Width!=report.width ||
               d.Height!=report.height || d.Format!=footprint.Footprint.Format || d.MipLevels!=1 ||
               d.DepthOrArraySize!=1 || d.SampleDesc.Count!=1 || !(d.Flags&D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET))
                return reject();
            current=source; // Device identity proved by the bridge before the first barrier.
        }
        if(!recording){
            if(!life.record(x.recording,uintptr_t(queue.Get())))return reject();
            recording=x.recording;target=x.target;
        }
        if(stages){
            capture(cmd,stageIndex+(beforeWhite?9:0));
            waitingBlack=beforeWhite;
            if(!beforeWhite)phase=++stageIndex==9?Phase::after:Phase::before;
            return true;
        }
        if(beforeWhite){
            capture(cmd,(tail112?4:3)+index);
            waitingBlack=true;
            return true;
        }
        waitingBlack=false;
        if(phase==Phase::ready){
            capture(cmd,0);phase=Phase::before;
        }else if(phase==Phase::before && group){
            // Require the #95 callback, but spend no copy on this boundary.
            phase=Phase::witness;
        }else if(phase==Phase::before || phase==Phase::witness){
            capture(cmd,1);phase=Phase::middle;
        }else{
            capture(cmd,phase==Phase::tail?3:2);
            phase=tail112 && phase==Phase::middle?Phase::tail:Phase::after;
        }
        return true;
    }
    // Called by submit with the very same serial assigned by hudtrace::collect.
    // This callback precedes ExecuteCommandLists and must NOT signal a fence.
    bool submission(uint64_t token,ID3D12CommandQueue* q,unsigned list){
        Access access(*this);
        if(phase==Phase::done || phase==Phase::rejected)return false;
        if(!recording || recording!=token)return false;
        if(!life.notify(token,uintptr_t(q)) || phase!=Phase::after || !list)return reject();
        report.list=list;return true;
    }
    // Require the recorded commands have ceased to be replayable. The old
    // resource lifetime still extends through completion of the queued copy.
    void retire(uint64_t token){
        std::lock_guard lock(mutex);
        life.reset(token);
    }
    bool matchesSource(ID3D12Resource* resource){
        std::lock_guard lock(mutex);
        return phase==Phase::pending && black && black.Get()==resource;
    }
    bool matches(ID3D12Resource* resource,ID3D12Resource* other=nullptr){
        std::lock_guard lock(mutex);
        return phase==Phase::after && black && resource==black.Get() &&
               (!dual || (white && white.Get()==other));
    }
    // Only on the ordered presentation thread after real queue submission,
    // and only if the matching TSV was published and no rows were dropped.
    bool present(ID3D12CommandQueue* q,unsigned epoch,unsigned frame,bool matched){
        Access access(*this);
        if(phase!=Phase::after || epoch!=report.epoch || !frame || !matched ||
           life.executions!=1 || q!=queue.Get())return reject();
        report.frame=frame;phase=Phase::pending;return true;
    }
    Phase poll(Report& out,bool allowRead=true,reticle::Draft* layer=nullptr,GlyphChanges* glyphs=nullptr,
               GlyphChanges* preceding=nullptr,GlyphChanges* wFirst=nullptr,GlyphChanges* wSecond=nullptr,
               GaugePixels* gaugeTrace=nullptr,CompassTrace* compass=nullptr){
        ComPtr<ID3D12CommandQueue> q;
        ComPtr<ID3D12Fence> f;
        ComPtr<ID3D12Resource> lease;
        Access access(*this);
        auto& lock=access.lock;
        if((phase!=Phase::pending && phase!=Phase::discarding) || signaling || scanning)return phase;
        auto action=life.next();
        if(action==Retirement::hold)return phase;
        if(action==Retirement::quarantine){phase=Phase::quarantine;return phase;}
        if(action==Retirement::signal){
            q=queue;f=fence;
            signaling=true;lock.unlock();
            const HRESULT hr=q->Signal(f.Get(),1);
            lock.lock();signaling=false;life.queued(SUCCEEDED(hr));
            if(FAILED(hr))reject();
            return phase;
        }
        if(action==Retirement::poll)life.completed(fence->GetCompletedValue());
        if(life.next()==Retirement::quarantine){reject();return phase;}
        if(!life.safe)return phase;
        if(life.discard){reject();return phase;}
        if(!allowRead)return phase;
        // Work in bounded row groups without holding up list reset/submission.
        // A concurrent cancel can release the owner's references after the
        // fence. Keep our local reference until Unmap, and withhold both
        // results unless the session is still pending on re-entry.
        lease=buffer;scanning=true;
        Report partial=report;
        const unsigned stop=std::min(nextRow+128u,partial.height);
        const size_t pitch=footprint.Footprint.RowPitch;
        lock.unlock();
        void* raw=nullptr;
        // Preserve the #23 -> #28 -> #31 summary for both capture schedules.
        const unsigned middle=stages?(stages->joint?3u:5u):1u,last=stages?(stages->joint?6u:8u):2u;
        const unsigned light=stages?9u:tail112?4u:3u;
        D3D12_RANGE range{nextRow*pitch,size_t((dual?2*light-1:last)*plane+stop*pitch)},none{};
        const bool mapped=SUCCEEDED(lease->Map(0,&range,&raw)) && raw;
        if(mapped){
            if(partial.mode!=Mode::group)layer=nullptr;
            if(partial.mode!=Mode::distanceProbe)glyphs=preceding=wFirst=wSecond=nullptr;
            if(preceding==glyphs)preceding=nullptr;
            if(!dual || wFirst==wSecond || wFirst==glyphs || wFirst==preceding ||
               wSecond==glyphs || wSecond==preceding)wFirst=wSecond=nullptr;
            if(layer)layer->lines(partial.frame,partial.width,partial.height,nextRow,stop);
            const auto* p=static_cast<const unsigned char*>(raw);
            for(unsigned y=nextRow;y<stop;++y){
                const auto* row=p+size_t(y)*pitch;
                for(unsigned x=0;x<partial.width;++x){
                    uint32_t a,b,c;
                    std::memcpy(&a,row+4*x,4);
                    std::memcpy(&b,row+middle*plane+4*x,4);
                    std::memcpy(&c,row+last*plane+4*x,4);
                    nonempty[0]|=a;nonempty[1]|=b;nonempty[2]|=c;
                    if(dual){
                        uint32_t wa,wb,wc;
                        std::memcpy(&wa,row+light*plane+4*x,4);
                        std::memcpy(&wb,row+(light+middle)*plane+4*x,4);
                        std::memcpy(&wc,row+(light+last)*plane+4*x,4);
                        nonempty[3]|=wa;nonempty[4]|=wb;nonempty[5]|=wc;
                        if(tail112){
                            uint32_t after,whiteAfter;
                            std::memcpy(&after,row+3*plane+4*x,4);
                            std::memcpy(&whiteAfter,row+7*plane+4*x,4);
                            nonempty[6]|=after;nonempty[7]|=whiteAfter;
                            partial.black112.note(c,after,x,y);
                            partial.white112.note(wc,whiteAfter,x,y);
                            if(after!=c || whiteAfter!=wc){
                                ++partial.union112;partial.note112(x,y);
                                if(compass)compass->note(y*partial.width+x,c,after,wc,whiteAfter);
                                partial.overlap110+=a!=b || wa!=wb;
                                partial.overlap111+=b!=c || wb!=wc;
                            }
                        }
                        if(partial.mode==Mode::gaugeText){
                            if(gaugeTrace)gaugeTrace->note(y*partial.width+x,a,b,c,wa,wb,wc);
                            if(a!=b || wa!=wb)partial.gauge[0].note(x);
                            if(b!=c || wb!=wc)partial.gauge[1].note(x);
                        }
                        if(partial.mode==Mode::gaugeBands){
                            if(stages)stages->note(y*partial.width+x,row+4*x,size_t(plane));
                            partial.bands[0].note(x,y,partial.width,a!=b || wa!=wb);
                            partial.bands[1].note(x,y,partial.width,b!=c || wb!=wc);
                        }
                        partial.whiteFirst.note(wa,wb,x,y);
                        partial.whiteSecond.note(wb,wc,x,y);
                        if(wFirst && wa!=wb)wFirst->note(y*partial.width+x,wa,wb);
                        if(wSecond && wb!=wc)wSecond->note(y*partial.width+x,wb,wc);
                    }
                    partial.first.note(a,b,x,y);
                    partial.second.note(b,c,x,y);
                    if(preceding && a!=b)preceding->note(y*partial.width+x,a,b);
                    if(glyphs && b!=c)glyphs->note(y*partial.width+x,b,c);
                    if(layer && (a!=b || b!=c))layer->note(x,y,a,b,c);
                }
            }
            lease->Unmap(0,&none);
        }
        lock.lock();scanning=false;
        if(phase!=Phase::pending)return phase;
        if(!mapped){reject();return phase;}
        report=partial;nextRow=stop;
        if(stop<report.height)return phase;
        if(stages && !stages->complete()){reject();return phase;}
        if(tail112 && (!nonempty[6] || !nonempty[7])){reject();return phase;}
        if(dual && (!nonempty[3] || !nonempty[4] || !nonempty[5])){reject();return phase;}
        if(!nonempty[0] || !nonempty[1] || !nonempty[2]){reject();return phase;}
        out=report;phase=Phase::done;return phase;
    }
    // Continue polling after cancellation. Quarantine never yields a report.
};
}
