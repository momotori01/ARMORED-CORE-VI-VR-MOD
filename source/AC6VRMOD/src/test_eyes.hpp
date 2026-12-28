#pragma once
// Both eyes of a fight without a headset: AC6VR_TEST_EYES=1..4 in an unattended AC TEST
// (--ac-test-operation, in the background too). Test option only, nothing here runs without it.
//
// The garage mock (mock_headset.hpp) draws the same two eyes, but only where nothing moves, nobody
// can be locked and the camera is not on the torso. Here a made-up head asks for the next camera
// exactly as a headset does (ac6::request), so the whole path of a mission runs: the torso from game
// memory, the hidden core, the markers, the held FCS circle, the replayed right eye, the separate
// HUD panel, the cockpit with its gloves. Only OpenXR is missing.
//
//   when    after the start sequence of the AC TEST (left/right trial, HUD qualification) until the
//           recording ends: about 8 to 30 s
//   where   hmd-<time>-<pid>/ beside the add-on, as in a headset session (hmd_record.hpp): a pair a
//           second, the HUD panel, session.tsv; and full-<n>-L/R.ppm, unscaled, three times
//   1 = straight ahead, 2 = the head turns and leans, 3 = fixed directions of 2 s (test_eyes_plan.hpp),
//   4 = the left arm, held
//   AC6VR_TEST_EYES_SAME=1: the right eye stands in the left one every other 7 s (testeyes::same)
//   AC6VR_TEST_EYES_GAPS=1: back to the flat picture for 3 s after every 5 s, as F8 or the end of a session does it.
//   AC6VR_TEST_VIEW=<s>: to the game's own view and back every so many seconds (view_trial.hpp)
//           The AC TEST's own images (manual-*.ppm) show whether the flat HUD is whole again
#include "mock_headset.hpp"
#include "pause_menu_layer.hpp"
#include "coop_skip_layer.hpp"
#include "marker_native.hpp"
#include "hmd_record.hpp"
#include "report_ring.hpp"
#include "camera.hpp"
#include "hud.h"
#include "hud_glass.hpp"
#include "hud_replay_gate.hpp"
#include "replay_stereo.h"
#include "test_eyes_plan.hpp"
#include <atomic>
#include <string>

namespace ac6 {
class TestEyes {
    testeyes::Mode mode{};
    MockHeadset* headset{};
    hmdrecord::Recorder* recorder{};
    std::wstring folder;
    unsigned garageFrames{};
    unsigned frames{},pairs{},panels{},skipped{},full{};    // since the eyes came on
    unsigned lastFrames{},lastPairs{},look{~0u};
    const char* why="";
    uint64_t began{},reported{},fullAt{};
    bool ready{},live{},ended{};
    bool gauges{};                                          // the HUD on the cabin's monitor too, as in the headset; AC6VR_GAUGES=0: not
    pausemenu::Layer pauseLayer;                            // the pages over the pause menu, as in Display
    coopskip::Layer skipLayer;
    bool alternate{},together{};                            // AC6VR_TEST_EYES_SAME, and its phase now
    bool gaps{};                                            // AC6VR_TEST_EYES_GAPS
    uint64_t restFrom{};                                    // the eyes went off for a while
    static constexpr uint64_t shown=5000,rest=3000;         // ms
    Microsoft::WRL::ComPtr<ID3D12Resource> plain;           // one full-size image on its way to a file

    static int64_t clock() noexcept {                       // ns, as an OpenXR runtime on Windows counts
        LARGE_INTEGER now{},hz{};
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&hz);
        return hz.QuadPart?now.QuadPart/hz.QuadPart*1000000000ll+now.QuadPart%hz.QuadPart*1000000000ll/hz.QuadPart:0;
    }
    // One eye with the HUD on the display of the cabin, as in the headset. panel() below shows the HUD by itself.
    hudglass::Glass glass;
    bool eye(const ervr::Dx12Frame& f,int i,const Pair& pair,const ervr::HudFrame& hud){
        auto& cabin=headset->cockpit;
        if(hud.valid && hud.tex && hud.texOverWhite && hud.width && cabin.ready() && glass.prepare(f.device,DXGI_FORMAT_R8G8B8A8_UNORM_SRGB)){
            const auto size=headset->output[i]->GetDesc();
            glass.aim(pair,pair.eye[i],hudglass::away(pair.board(),{pair.board(),{2.8f,2.8f*float(hud.height)/float(hud.width)}}),
                      {hud.tex,hud.texOverWhite,hud.format,hud.width,hud.height,ervr::Dx12Blitter::StorageIsGammaEncoded(hud.format)},
                      unsigned(size.Width),size.Height,gauges);
            cabin.onDisplay={&glass,&hudglass::Glass::call};
        }
        const bool done=headset->eye(f,i,pair);
        cabin.onDisplay={};
        return done;
    }
    void panel(const ervr::Dx12Frame& f,const Pair& pair,uint64_t now,const ervr::HudFrame& hud){
        if(!hud.valid || !hud.tex || !hud.texOverWhite) return;
        ervr::BlitParams bp;                                // as MockHeadset::complete()
        bp.linearizeSrc=ervr::Dx12Blitter::StorageIsGammaEncoded(hud.format);
        bp.dstFormat=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        bp.srcIsShaderResource=true;
        bp.src2=hud.texOverWhite;
        bp.alphaMode=ervr::BlitParams::Alpha::Dual;
        const auto size=headset->output[2]->GetDesc();
        skipLayer.bind(bp,f.device,unsigned(size.Width),size.Height,skipNote,skipJapanese);
        pauseLayer.bind(bp,f.device,unsigned(size.Width),size.Height,pauseFace,reportFace);
        if(!headset->blit.Copy(f.queue,hud.tex,D3D12_RESOURCE_STATE_RENDER_TARGET,headset->output[2],
                               D3D12_RESOURCE_STATE_RENDER_TARGET,bp)) return;
        ++panels;
        shot(f,2,now,pair.time);
    }
    void shot(const ervr::Dx12Frame& f,int which,uint64_t now,XrTime time){
        using hmdrecord::Shot;
        if(recorder->active()) recorder->image(f.queue,headset->output[which],D3D12_RESOURCE_STATE_RENDER_TARGET,
            which==0?Shot::left:which==1?Shot::right:Shot::hud,now,time);
        if(reportRing) reportRing->see(f.queue,headset->output[which],D3D12_RESOURCE_STATE_RENDER_TARGET,
            which==0?Shot::left:which==1?Shot::right:Shot::hud,now,time);
    }
    // One eye as it is, 2804x2804. The file is written by a worker; the texture is reused in queue order.
    void unscaled(const ervr::Dx12Frame& f,int eye){
        auto* src=headset->output[eye];
        auto desc=src->GetDesc();
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        if(!plain && FAILED(f.device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
            D3D12_RESOURCE_STATE_PRESENT,nullptr,IID_PPV_ARGS(&plain)))) return;
        const auto name=recorder->directory()+L"full-"+std::to_wstring(full)+(eye?L"-R.ppm":L"-L.ppm");
        if(!headset->blit.Copy(f.queue,src,D3D12_RESOURCE_STATE_RENDER_TARGET,plain.Get(),D3D12_RESOURCE_STATE_PRESENT,{}) ||
           !ervr::Dx12DumpBackbuffer(f.queue,plain.Get(),name.c_str())) LOGW("Test eyes: full-size image %u failed",full);
    }
    void report(uint64_t now){
        if(now-reported<5000) return;
        const double seconds=double(now-reported)/1000.;
        LOGI("Test eyes: %.1fs frames=%u pairs=%u (%.1f a second) skipped=%u panels=%u hud_left_out=%llu%s%s",seconds,frames-lastFrames,pairs-lastPairs,
             double(pairs-lastPairs)/seconds,skipped,panels,ac6::hudgate::left.exchange(0),*why?" last_skip=":"",why);
        reported=now;lastFrames=frames;lastPairs=pairs;why="";
    }
    [[nodiscard]] Tracking next(const ervr::Dx12Frame& f,uint64_t now){
        const int64_t ms=int64_t(now-began);
        if(mode==testeyes::Mode::look)
            if(const auto n=unsigned(testeyes::at(ms));n!=look){
                look=n;
                LOGI("Test eyes: looking %s yaw=%.0f pitch=%.0f tick=%llu",testeyes::looks[n].name,testeyes::looks[n].yaw,
                     testeyes::looks[n].pitch,now);
            }
        Tracking sample;
        sample.time=clock();
        sample.aspect=float(f.width)/f.height;
        sample.recenter=!frames;
        if(const bool normal=!viewmode::cockpit();normal!=headset->cockpit.plain){
            headset->cockpit.look(normal);
            LOGI("Test eyes: %s tick=%llu",normal?"the game's own view":"the cockpit",now);
        }
        sample.plain=headset->cockpit.plain;
        auto eyes=testeyes::eyes(testeyes::head(mode,ms));
        if(alternate){
            if(const bool same=testeyes::same(ms);same!=together || !frames){
                together=same;
                LOGI("Test eyes: the right eye is %s tick=%llu",same?"the left one":"its own",now);
            }
            if(together) eyes[1]=eyes[0];
        }
        for(int i=0;i<2;++i) sample.eyes[i]=eyes[i];
        return sample;
    }
public:
    pausemenu::Face pauseFace;                              // what stands over the pause menu now
    report::Face reportFace;
    report::Ring* reportRing{};                             // the VR bug report's pictures
    bool skipNote{},skipJapanese{};
    [[nodiscard]] bool on() const noexcept {return mode!=testeyes::Mode::off;}
    [[nodiscard]] bool showing() const noexcept {return live;}
    // DllMain, before any device. `mesh` is the cockpit beside the add-on; AC6VR_COCKPIT=0 leaves it out.
    bool setup(const std::wstring& addon,MockHeadset& eyes,hmdrecord::Recorder& record,const std::wstring& mesh){
        wchar_t text[4]{};
        const auto n=GetEnvironmentVariableW(L"AC6VR_TEST_EYES",text,4);
        mode=n<4?testeyes::mode(text,n):testeyes::Mode::off;
        if(!on()) return false;
        folder=addon;headset=&eyes;recorder=&record;
        const bool bare=GetEnvironmentVariableW(L"AC6VR_COCKPIT",text,4)==1 && text[0]==L'0';
        if(!bare && GetFileAttributesW(mesh.c_str())!=INVALID_FILE_ATTRIBUTES) headset->cabin=mesh;
        gauges=!(GetEnvironmentVariableW(L"AC6VR_GAUGES",text,4)==1 && text[0]==L'0');
        alternate=GetEnvironmentVariableW(L"AC6VR_TEST_EYES_SAME",text,4)==1 && text[0]==L'1';
        gaps=GetEnvironmentVariableW(L"AC6VR_TEST_EYES_GAPS",text,4)==1 && text[0]==L'1';
        LOGI("Test eyes: mode=%d cockpit=%d same=%d gaps=%d",int(mode),int(!headset->cabin.empty()),int(alternate),int(gaps));
        return true;
    }
    // Present thread, right after consume(). `active` and `presented` are what the replay asks the add-on for.
    // `picture`: the pair the picture in the back buffer was drawn with (picture_pose.hpp).
    void begin(const ervr::Dx12Frame& f,const Observed& obs,const std::optional<Pair>& picture,std::atomic<bool>& active,const Pair*& presented){
        // Textures, shaders and meshes while the garage stands still: later it would cost frames of the trials.
        if(obs.reads==1 && obs.writes==1 && garageFrames<=60 && ++garageFrames==60){
            ready=headset->ensure(f);
            if(!ready) LOGE("Test eyes: no eye buffers");
        }
        active=live;
        presented=live && picture?&*picture:nullptr;
        ervr::ReplayStereoFrameEnd();
        ervr::ReplayStereoOnPresent(f);
    }
    // The end of the same present, whichever way it was left. `go`: the fight is on and no other test
    // needs the camera. `row` writes one line of state.
    template<class Row>
    void end(const ervr::Dx12Frame& f,void* swapchain,const char* header,bool go,std::atomic<bool>& active,const Pair*& presented,Row&& row){
        const auto now=GetTickCount64();
        if(live){
            ++frames;
            bool both=false;
            if(presented && ervr::ReplayStereoCanSubmit()){
                const Pair& pair=*presented;
                nativemarker::source.prepare(*headset,pair,f.device,f.queue,markercompass::onBoard(pair));
                // Before the eyes, as in the headset (addon.cpp): the cabin's monitor shows the same HUD.
                ervr::HudFrame hud;
                const bool taken=ervr::HudTakeFrame(hud);
                headset->instruments=taken && gauges && hud.valid?hud.tex:nullptr;
                const bool left=eye(f,0,pair,hud);
                const bool big=left && full<3 && now-began>=2500+full*7000ull && now!=fullAt;
                if(left){shot(f,0,now,pair.time);if(big) unscaled(f,0);}
                if(ervr::ReplayStereoSubmitSecondEye(f)) both=left && eye(f,1,pair,hud);
                if(both){
                    ++pairs;
                    shot(f,1,now,pair.time);
                    if(big){
                        unscaled(f,1);
                        LOGI("Test eyes: full-size pair %u tick=%llu",full,now);
                        fullAt=now;++full;
                    }
                    if(taken) panel(f,pair,now,hud);
                }
                headset->instruments=nullptr;
            } else {
                ++skipped;
                why=presented?ervr::ReplayStereoBlocker():"no camera write";
            }
            if(recorder->frame(now)) row(now,both);
            report(now);
        }
        ervr::ReplayStereoPresentEnd(f);
        if(live){ervr::HudNoteStereoFrame();ervr::HudNoteSubmitLive();}
        const bool pause=gaps && (live?now-began>=shown:restFrom && now-restFrom<rest);
        if(go && ready && !ended && !pause){
            if(!live){
                live=true;
                began=reported=now;
                ervr::HudSetEnabledOverride(1);
                if(!restFrom) recorder->start(folder,header);
                LOGI("Test eyes: on tick=%llu",now);
            }
            request(next(f,now));
        } else if(live){
            // The next camera write gives the field of view, the core and the flat sight back.
            live=false;
            if(pause && go) restFrom=now;
            else ended=true;
            active=false;
            endMissionTracking();
            LOGI("Test eyes: %s tick=%llu frames=%u pairs=%u skipped=%u panels=%u full=%u",ended?"off":"flat for a while",now,frames,pairs,skipped,panels,full);
            ervr::HudSetEnabledOverride(0);
            ervr::HudOnPresent(swapchain);
        }
        if(live) ervr::HudOnPresent(swapchain);
        presented=nullptr;
    }
    void close(){plain.Reset();pauseLayer.release();skipLayer.release();live=false;ended=true;}
};
}  // namespace ac6
