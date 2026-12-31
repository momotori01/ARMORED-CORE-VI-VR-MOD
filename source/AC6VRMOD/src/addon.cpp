#include "camera.hpp"
#include "camera_work.hpp"
#include "view_mode.hpp"
#include "training_view.hpp"
#include "seat_presentation.hpp"
#include "ac_test_strafe.hpp"
#include "mock_headset.hpp"
#include "shader_probe.hpp"
#include "config.h"
#include "game_er.h"
#include "hud.h"
#include "replay_stereo.h"
#include "stereo.h"
#include "log.h"
#include "click_output.hpp"
#include "silent_run.hpp"
#include <MinHook.h>
#include <reshade.hpp>
#include "passes.hpp"
#include "hud_draw_probe.hpp"
#define AC6VR_MARKER_BRIDGE 1
#include "marker_sources.hpp"
#undef AC6VR_MARKER_BRIDGE
#include "lock_transfer.hpp"
#include "marker_native.hpp"
#include "marker_plain.hpp"
#include "core_draw_log.hpp"
#include "core_test_seat.hpp"
#include "core_look.hpp"
#include "core_reads.hpp"
#include "rig_observer.hpp"
#include "garage_display.hpp"
#include "garage_inspect_win.hpp"
#include "manual_trace.hpp"
#include "menu_keys.hpp"
#include "background_input.hpp"
#include "manual_camera.hpp"
#include "ac_test_manual_display.hpp"
#include "ac_test_operation_record.hpp"
#include "ac_test_display.hpp"
#include "garage_hud_capture.hpp"
#include "memory_hold.hpp"
#include "hud_delta_session.hpp"
#include "hud_stretch.hpp"
#include "seat_hud_capture.hpp"
#include "native_stop.hpp"
#include "ac6_vitals.hpp"
#include "arm_trace_exchange.hpp"
#include "coop_fighters.hpp"
#include "coop_foes_link.hpp"
#include "coop_foes_reaction_trial.hpp"
#include "coop_foes_lead.hpp"
#include "coop_map_scene.hpp"
#include "coop_foes_mind.hpp"
#include "friend_tags.hpp"
#include "coop_foes_trial.hpp"
#include "coop_garage_present.hpp"
#include "coop_down_trial.hpp"
#include "coop_partner_native.hpp"
#include "coop_lobby_draw.hpp"
#include "coop_lobby_mock.hpp"
#include "coop_lobby_panel.hpp"
#if __has_include("voice_memory.hpp")
#include "voice_memory.hpp"
#endif
#include "coop_scale_file.hpp"
#include "coop_squad_rows.hpp"
#include "coop_record.hpp"
#include "coop_squad_steam.hpp"
#include "coop_squadron.hpp"
#include "coop_first.hpp"
#include "coop_title.hpp"
#include "coop_home.hpp"
#include "coop_mission_news.hpp"
#include "coop_script_hook.hpp"
#include "coop_script_radio.hpp"
#include "coop_skip.hpp"
#include "coop_catch_up_live.hpp"
#include "coop_start_aside.hpp"
#include "coop_start_wait.hpp"
#include "coop_start_gate.hpp"
#include "start_hold.hpp"
#include "coop_notice.hpp"
#include "coop_story.hpp"
#include "coop_air.hpp"
#include "coop_ally_lock.hpp"
#include "voice_lobby.hpp"
#include "voice_memory.hpp"
#include "voice_friends.hpp"
#include "frame_cost.hpp"
#include "vram_watch.hpp"
#include "stall_log.hpp"
#include "unseen_rate.hpp"
#include "dark_eye.hpp"
#include "flare_once.hpp"
#include "shadow_fit.hpp"
#include "shadow_keep.hpp"
#include "game_quality.hpp"
#if __has_include("smaa.hpp")
#include "smaa.hpp"
#endif
#include "narrow_view.hpp"
#include "cinema_view.hpp"
#include "world_ends.hpp"
#include "sound_level.hpp"
#include "start_voice.hpp"
#include "cabin_spark_sound.hpp"
#include "hmd_record.hpp"
#include "own_head.hpp"
#include "pause_page.hpp"
#include "pause_rows.hpp"
#include "report_filing.hpp"
#include "report_names.hpp"
#include "report_ring.hpp"
#include "picture_pose.hpp"
#include "test_eyes.hpp"
#include "window_mirror.hpp"
#include "view_mode.hpp"
#include "desktop_view.hpp"
#include "view_trial.hpp"
#include "present_core.hpp"
#include "ac6_strafe_hook.hpp"
#include "ac6_arms_hook.hpp"
#include "arm_trace_solo.hpp"
#include "weapon_hold.hpp"
#include "ac6_look_option.hpp"
#include "choice_test.hpp"
#include "ac6_scene.hpp"
#include "scene_copy.hpp"
#include "camera_search.hpp"
#include "seat_start.hpp"
#include "page_wait.hpp"
#include "slow_motion.hpp"
#include "crash_note.hpp"
#include "scene_view.hpp"
#include "ac6_downed_trial.hpp"
#include <atomic>
#include <memory>
#include <string>
#include <mutex>
#include <set>

#include "hd_parts.hpp"
namespace ervr { bool TryRetireTestMirror();void HudForgetStereoFrame(); }

namespace {
using namespace ac6;
using namespace ervr;
using namespace reshade;
bool replay=false;
bool mock=false;
bool motion=false;
bool garage=false;
using GarageReady=void (*)(BOOL);
GarageReady garageReady=nullptr;
bool tracePasses=false;
bool traceCore=false;
bool coreGarage=false;
bool coreInspect=false;
// --memory-garage: no close on the camera; the lock holder closes the game.
bool memoryHold=false;
bool holdQuiet=false;
unsigned holdMinutes=ac6::hold::defaultMinutes;
bool movingSeat=false;
bool nativeStrafe=false;
bool mountSeat=false;
trainingview::MountTrial mountTrial;
bool acTest=false;
bool acTestOperation=false;
bool seatCalibration=false;
using StrafePulse=int (*)(HWND,uint64_t,uint64_t,unsigned,unsigned,bool,bool,float,float);
StrafePulse strafePulse{};
actest::StrafeSeat strafeSeat;
actest::NativeStop nativeStop;
bool nativeStopRecorded(int64_t qpc){
    auto boot=GetModuleHandleW(L"AC6VRBoot.dll");
    wchar_t path[1024]{};
    auto n=boot?GetModuleFileNameW(boot,path,1024):0;
    if(!n || n>=1024 || !wcsrchr(path,L'\\'))return false;
    auto name=wcsrchr(path,L'\\')+1;
    if(wcscpy_s(name,1024-(name-path),L"boot.log"))return false;
    HANDLE h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(h==INVALID_HANDLE_VALUE)return false;
    char bytes[8192];
    DWORD used{};
    LARGE_INTEGER hz{};
    const bool ok=GetFileType(h)==FILE_TYPE_DISK && ReadFile(h,bytes,sizeof(bytes),&used,nullptr) &&
        used && used<sizeof(bytes) && QueryPerformanceFrequency(&hz);
    CloseHandle(h);
    return ok && actest::stoppedBoot({bytes,used},GetCurrentThreadId(),qpc,hz.QuadPart);
}
trainingview::Trial seatTrial;
bool acTestManual=false;
menu::Connect manualConnect{};
unsigned manualOrigin{},manualFrame{};
actest::ManualDisplay manualDisplay;
unsigned previewFenceIndex{};
actest::OperationRecord operationRecord;
SeatProbe seatProbe;
static_assert(actest::ManualDisplay::followMs==menu::CombatLog::duration);
static_assert(manualcamera::Recorder::durationMs==menu::Changes::duration);
void stopManual(){
    stopViewTiming();
    seatProbe.flush();
    manualcamera::flush();
    menu::trace.update(manualFrame,false);
    if(manualConnect){manualConnect(nullptr);manualConnect=nullptr;}
    if(garageReady) garageReady(FALSE);
}
actest::DisplayProbe testDisplay;
garagehud::Mode garageHudMode{};
garagehud::Dual garageDual;
garagehud::Commands garageCommands;
actest::SeatHudCapture seatHud;
inspect::Session inspection;
// Offline measurements must never request exclusive display ownership.
// The launcher selects WINDOW. Reject any late attempt before DXGI acts.
GarageDisplay garageDisplay;
bool garageWindow(api::device_api type,api::swapchain_desc& desc,void*){
    if(!GarageDisplay::requireWindow(type,desc)) return false;
    LOGW("Garage forced a windowed swap chain at creation");
    return true;
}
bool garageFullscreen(api::swapchain*,bool exclusive,void*){
    return garageDisplay.reject(exclusive,[]{
        LOGW("Garage blocked exclusive fullscreen. Measurement cancelled.");
    });
}
std::wstring coreFolder;
// One diagnostic frame. Copy the validated sparse layer in the synchronous
// sink and write the local recording only after the final buffer is unmapped.
thread_local std::vector<uint32_t> calibrationLayer;
void collectCalibrationLayer(const huddelta::reticle::View& v) noexcept {
    if(!seatCalibration || !acTestOperation || v.width!=1920 || v.height!=1080 ||
       !v.frame || v.qpc<=0 || v.rgba.size()!=size_t(v.width)*v.height ||
       v.changed.size()!=size_t(v.first)+v.second || v.changed.size()>16384 ||
       !v.first || !v.second || v.additive>v.changed.size()) return;
    try{
        auto& data=calibrationLayer;
        data.clear();
        data.reserve(8+2*v.changed.size());
        data={v.frame,v.width,v.height,uint32_t(v.qpc),uint32_t(v.qpc>>32),
              v.first,v.second,v.additive};
        for(auto i:v.changed){
            if(i>=v.rgba.size() || !v.rgba[i]){data.clear();return;}
            data.push_back(i);data.push_back(v.rgba[i]);
        }
    }catch(...){calibrationLayer.clear();}
}
void archiveCalibrationLayer() noexcept {
    if(calibrationLayer.empty())return;
    auto data=std::move(calibrationLayer);
    calibrationLayer.clear();
    if(coreFolder.empty() || garageDisplay.cancelled.load())return;
    try{
        const auto path=coreFolder+L"reticle.ac6layer";
        auto handle=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(handle==INVALID_HANDLE_VALUE){LOGW("AC TEST layer file unavailable");return;}
        DWORD bytes=0,n=DWORD(data.size()*sizeof(uint32_t));
        const bool ok=WriteFile(handle,"AC6LYR01",8,&bytes,nullptr) && bytes==8 &&
                      WriteFile(handle,data.data(),n,&bytes,nullptr) && bytes==n;
        if(!CloseHandle(handle) || !ok)LOGW("AC TEST layer file incomplete");
    }catch(...){LOGW("AC TEST layer file unavailable");}
}
bool useHud=false,requestHD=false;
unsigned mockFrames=0;
unsigned mockLimit=240;
constexpr unsigned burstStart=MockHeadset::start;
constexpr unsigned captureStart=MockHeadset::end-MockHeadset::samples;
constexpr corelook::Hold lookHold{burstStart,MockHeadset::end};
MockHeadset simulated;
std::atomic<bool> active{false};
std::atomic<bool> worldLeaves{false};   // world_ends.hpp: the mission's world is being taken down, no second eye
ac6::worldends::Watch mapStep;          // present thread: the step that runs the map
bool secondEye=false;                   // present thread: the last picture had both eyes
thread_local const Pair* presented=nullptr;
// Present thread: the pair the picture in the back buffer was drawn with, with the time of this present.
picture::Line pictureLine;
std::optional<Pair> picturePair;
bool pictureEye{};    // that picture is one of our eyes, with or without its pair
bool pictureMatched{true};
thread_local bool inPresent=false;
Display* display=nullptr;
ac6::LobbyRadio* lobbyRadio=nullptr; // the voice of a lobby (speakInLobby), never destroyed
hmdrecord::Recorder sessionRecord; // AC6VR_HMD_RECORD=1 only
// The VR bug report of the pause menu (docs/pause_button.md): report-<time>-<pid> beside the add-on, and a zip beside
// AC6VR.exe. Nothing is sent. AC6VR_REPORT_RING=1: also the pictures of the ten seconds before the button, at most 200 MB of the
// GPU's memory. 2, to measure them: ten seconds without, ten with, and so on.
report::Take reportTake;
report::Ring reportRing;
report::Rows reportRows;
bool reportRolls{};                                         // play, and no report under way: the lines before the button are kept
report::Filing reportFiling;
hmdrecord::Pace reportPace;
std::unique_ptr<hmdrecord::Recorder> reportRecord;
bool reportPictures{};
// The two rows of this MOD in the pause menu and the pages behind them (docs/pause_menu.md).
pauserows::Rows pauseRows;
pausemenu::Menu pauseMenu;
pausemenu::Face pauseFace;
ac6::cooppage::Page coopPage;                              // the lobby, where there is no garage (docs/coop_first.md)
bool atTitle{};                                             // coopsortie::Where::Title
bool settingDefault(std::string_view name){
    const auto key="AC6VR_"+std::string(name);
    char value[2]{};
    const bool set=GetEnvironmentVariableA(key.c_str(),value,2)==1;
    return name=="SPLIT" || name=="HITS"?!set || value[0]!='0':set && value[0]=='1';
}
// What the launcher does not say is as nobody has changed it. Before anything reads it: the cabin (xr.cpp), the line below, and the file of the settings (settingDefault).
[[maybe_unused]] const bool firstValues=[]{
    for(const auto& [key,row]:{std::pair{L"AC6VR_BODY",options::Body},std::pair{L"AC6VR_CUTSCENES",options::Cutscenes}})
        if(!GetEnvironmentVariableW(key,nullptr,0)) SetEnvironmentVariableW(key,options::first(row)?L"1":L"0");
    return true;
}();
// AC6VR_CUTSCENES=1, or the pause menu, from the next one on: a cutscene with the player's own AC is seen from its cockpit. All others stay in the cinema.
bool cutscenesWanted=[]{
    wchar_t option[2]{};
    return GetEnvironmentVariableW(L"AC6VR_CUTSCENES",option,2)==1 && option[0]==L'1';
}();
TestEyes testEyes; // AC6VR_TEST_EYES in an unattended AC TEST only
template<class F> struct AtExit { F run; ~AtExit(){run();} };
ID3D12CommandQueue* primary=nullptr;
bool attached=false, attempted=false;
relink::Keeper keeper; // looks for a headset that is gone, or was not there at the start
bool wasArmed=false;
bool pairShown=false;  // the present before showed both eyes
SeatPresentation seatPresentation;
unsigned steady=0, frames=0, submitted=0;
uint32_t lastWidth=0,lastHeight=0;
std::wstring folder;
struct MotionCapture {
    Dx12Blitter blit;
    ID3D12Resource* thumb=nullptr;
    // Readbacks complete on a worker. Both eyes reuse this resource in
    // direct queue order and retain it until device teardown.
    Microsoft::WRL::ComPtr<ID3D12Resource> full;
    std::wstring directory;
    // The motion sequence is downsampled. Preserve one unscaled eye pair
    // before the timed samples so fine cockpit detail can be checked too.
    bool fullSize(const Dx12Frame& f,int eye){
        auto src=simulated.output[eye];
        auto desc=src->GetDesc();
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        if(!full && FAILED(f.device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
            D3D12_RESOURCE_STATE_PRESENT,nullptr,IID_PPV_ARGS(&full)))) return false;
        auto name=directory+(eye?L"\\eye-R.ppm":L"\\eye-L.ppm");
        if(!blit.Copy(f.queue,src,D3D12_RESOURCE_STATE_RENDER_TARGET,full.Get(),
                     D3D12_RESOURCE_STATE_PRESENT,BlitParams{})) return false;
        return Dx12DumpBackbuffer(f.queue,full.Get(),name.c_str());
    }
    bool open(){
        if(directory.empty()){
            directory=folder+L"burst-"+std::to_wstring(GetCurrentProcessId());
            if(!CreateDirectoryW(directory.c_str(),nullptr)){ directory.clear();return false; }
            LOGI("motion capture burst-%u",GetCurrentProcessId());
        }
        return true;
    }
    // AC6VR_TEST_SEAT_LOOK only: one fixed direction of the seat.
    ID3D12Resource* half=nullptr;
    bool look(const Dx12Frame& f,unsigned index,int eye){
        if(!open()) return false;
        if(!half){
            D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
            auto desc=simulated.output[eye]->GetDesc();
            desc.Width/=2;desc.Height/=2;
            if(!blit.Ensure(f.device) || FAILED(f.device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,
                &desc,D3D12_RESOURCE_STATE_PRESENT,nullptr,IID_PPV_ARGS(&half)))) return false;
        }
        BlitParams params;
        params.srcIsShaderResource=true;
        if(!blit.Copy(f.queue,simulated.output[eye],D3D12_RESOURCE_STATE_RENDER_TARGET,half,D3D12_RESOURCE_STATE_PRESENT,params)) return false;
        wchar_t suffix[32];
        swprintf_s(suffix,L"\\look-%02u-%c.ppm",index,eye?L'R':L'L');
        return Dx12DumpBackbuffer(f.queue,half,(directory+suffix).c_str());
    }
    bool lookRaw(const Dx12Frame& f,unsigned index){
        wchar_t suffix[32];
        swprintf_s(suffix,L"\\look-%02u-raw.ppm",index);
        return open() && Dx12DumpBackbuffer(f.queue,f.backBuffer,(directory+suffix).c_str());
    }
    bool save(const Dx12Frame& f,unsigned frame,int eye){
        if(!open()) return false;
        if(!thumb){
            D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            desc.Width=320; desc.Height=180;
            desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
            desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
            desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            if(!blit.Ensure(f.device) || FAILED(f.device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,
                &desc,D3D12_RESOURCE_STATE_PRESENT,nullptr,IID_PPV_ARGS(&thumb)))) return false;
        }
        BlitParams params;
        params.srcIsShaderResource=true;
        if(!frame && !simulated.cabin.empty() && !fullSize(f,eye))
            LOGW("Full size cockpit capture failed for eye %d",eye);
        if(!blit.Copy(f.queue,simulated.output[eye],D3D12_RESOURCE_STATE_RENDER_TARGET,thumb,D3D12_RESOURCE_STATE_PRESENT,params)) return false;
        wchar_t suffix[32];
        swprintf_s(suffix,L"\\motion-%03u-%c.ppm",frame,eye?L'R':L'L');
        return Dx12DumpBackbuffer(f.queue,thumb,(directory+suffix).c_str());
    }
    void close(){
        if(half){blit.WaitIdle();half->Release();half=nullptr;if(!thumb) blit.Release();}
        if(thumb){blit.WaitIdle();blit.Release();thumb->Release();thumb=nullptr;}
        full.Reset();
    }
} capture;
// Five status integers and three garage update words shared with this process's launcher. No camera or user data.
struct SessionStatus {
    HANDLE mapping{};
    LONG* values{};
    void open(){
        std::wstring name=L"Local\\AC6VR.Status."+std::to_wstring(GetCurrentProcessId());
        mapping=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,32,name.c_str());
        if(mapping) values=static_cast<LONG*>(MapViewOfFile(mapping,FILE_MAP_WRITE,0,0,32));
    }
    // The game's own language: 1 Japanese, 2 any other. Stays 0 until a save has been read (followLanguage).
    void speak(bool ja){if(values) InterlockedExchange(values+4,ja?1:2);}
    void set(LONG state){
        ac6::crashnote::scene.stage=int(state);
        if(!values) return;
        InterlockedExchange(values+2,LONG(lastWidth));
        InterlockedExchange(values+3,LONG(lastHeight));
        InterlockedExchange(values+1,LONG(submitted));
        InterlockedExchange(values,state);
    }
    void close(){
        if(values) UnmapViewOfFile(values);
        if(mapping) CloseHandle(mapping);
        values=nullptr;
        mapping=nullptr;
    }
} status;
// The launcher's stereo switch (F8). `turn`: set it, as the pause menu does. Empty without a launcher.
std::optional<bool> stereoSwitch(std::optional<bool> turn={}){
    static const std::wstring name=L"Local\\AC6VR.Mission."+std::to_wstring(GetCurrentProcessId());
    HANDLE permission=OpenEventW(SYNCHRONIZE|(turn?EVENT_MODIFY_STATE:0),FALSE,name.c_str());
    if(!permission) return {};
    if(turn) *turn?SetEvent(permission):ResetEvent(permission);
    bool enabled=WaitForSingleObject(permission,0)==WAIT_OBJECT_0;
    CloseHandle(permission);
    return enabled;
}
bool missionEnabled(){return stereoSwitch().value_or(false);}
std::atomic<unsigned> pipelineCount{}, namedCount{};
std::mutex labelGuard;
std::set<std::string> labels;

void pipelineProbe(api::device* d,api::pipeline_layout,uint32_t count,
                   const api::pipeline_subobject* objects,api::pipeline pipeline){
    if(d->get_api()!=api::device_api::d3d12) return;
    using Type=api::pipeline_subobject_type;
    for(uint32_t i=0;i<count;++i){
        auto& o=objects[i];
        if(!o.data || !o.count || (o.type!=Type::pixel_shader && o.type!=Type::compute_shader)) continue;
        ++pipelineCount;
        auto code=static_cast<const api::shader_desc*>(o.data);
        auto label=shaderLabel(code->code,code->code_size);
        if(label.empty()) continue;
        if(tracePasses && o.type==Type::pixel_shader) passes::label(pipeline,label);
        ++namedCount;
        std::lock_guard<std::mutex> lock(labelGuard);
        std::string key=o.type==Type::pixel_shader?"PS ":"CS ";
        key.append(label);
        if(labels.size()<2048 && labels.insert(key).second) LOGI("pipeline %s",key.c_str());
    }
}

bool paceDisplay(api::device_api api,reshade::api::swapchain_desc& desc,void*){
    if(api!=reshade::api::device_api::d3d12 || desc.fullscreen_state) return false;
    // The XR runtime paces VR. Avoid a second wait on the monitor.
    desc.sync_interval=0;
    LOGI("Requested desktop sync interval 0 for VR");
    return true;
}
void device(api::device* d){
    if(replay && d->get_api()==api::device_api::d3d12)
        ReplayStereoOnInitDevice(reinterpret_cast<ID3D12Device*>(d->get_native()));
}
void resource(api::device* d,const api::resource_desc& desc,const api::subresource_data*,
              api::resource_usage,api::resource res){
    if(!res.handle || d->get_api()!=api::device_api::d3d12) return;
    if(desc.type==api::resource_type::buffer && desc.buffer.size>=(64ull<<20))
        LOGI("large buffer %llu bytes heap=%d",desc.buffer.size,int(desc.heap));
    if(replay) ReplayStereoOnInitResource(reinterpret_cast<ID3D12Resource*>(res.handle),
                                          int(desc.heap),desc.type==api::resource_type::buffer);
}
void destroyResource(api::device* d,api::resource res){
    if(replay && d->get_api()==api::device_api::d3d12)
        ReplayStereoOnDestroyResource(reinterpret_cast<ID3D12Resource*>(res.handle));
}
ac6::coopnative::LobbyDraw& lobbyDraw=*new ac6::coopnative::LobbyDraw;  // the lobby's list in the finished picture; never destroyed
void releaseStart() noexcept;    // the stage of loading that shareGate() holds is the game's own again
void closeLobby();               // the friends see at once that this PC has gone
void destroyDevice(api::device* d){
    if(d->get_api()!=api::device_api::d3d12 || !primary) return;
    ac6::openMarkerWindow(ac6::markerSources,0);
    ac6::nativemarker::source.reset();
    active=false;
    if(acTestManual) stopManual();
    if(acTestOperation){operationRecord.close();stopViewTiming();seatProbe.flush();}
    allowCoreHide(false);
    endMissionTracking();
    seatPresentation={};
    armtrace::armExchange().request(0);
    GaragePresent::open(nullptr,0);
    publishPad(nullptr);
    testEyes.close();
    sessionRecord.close();
    if(reportRecord) reportRecord->close();
    reportRecord.reset();
    reportRing.close();
    lobbyDraw.release();
    releaseStart();
    if(lobbyRadio) lobbyRadio->stop();
    closeLobby();
    ac6::ownVoice().step(ac6::lobbyVoice().get(),display?std::optional(display->radio().enabled):std::nullopt,std::chrono::steady_clock::now(),true);
    ac6::friendVoices().flush();
    mastervolume::output().back();
    clicksound::device().close();
    delete display;
    keeper.close();
    capture.close();
    simulated.close();
    display=nullptr;
    if(useHud) HudOnDeviceLost();
    status.close();
    // ERVR replay hooks have process lifetime, so require restart on device loss.
    attempted=true;
    attached=false;
    LOGI("D3D12 shutdown, submitted %u pairs",submitted);
}
// AP, ACS and shutdown of the local AC (ac6_vitals.hpp): read and logged in every run and
// shown in the solo cockpit. AC6VR_CABIN_VITALS=0 leaves the display out
// takes it away at once during play (red, blackout and sparks) and brings it back.
// Reads only. A co-op room has priority inside updateLocalDamage.
ac6::vitals::Result vitalsNow;
scene::Reading sceneNow;  // what followScene() read last
ULONGLONG sortieAt{};     // when the last sortie began
// AC6VR_TEST_VITALS_LOSS=2..9: the cockpit counts every loss of AP that many times. Test runs only.
int testLoss(){
    static const int times=[]{
        wchar_t option[2]{};
        return GetEnvironmentVariableW(L"AC6VR_TEST_VITALS_LOSS",option,2)==1 && option[0]>=L'2' && option[0]<=L'9'?option[0]-L'0':1;
    }();
    return times;
}
// What the solo cockpit makes of the numbers, in every run and for the log only: a red or dark
// cabin at a wrong moment shows without a headset. Never reaches the display.
void rehearseVitals(uint64_t now,bool cinema){
    static ac6::vitals::Rehearsal rehearsal;
    static uint64_t seen=0;
    if(now==seen) return;                      // the clock has steps of 16 ms: two frames in one step are one look
    seen=now;
    if(const auto lamp=rehearsal.step(ac6::vitals::view(int64_t(now)*1000000,cinema,vitalsNow,sceneNow),
                                      ac6::vitals::heavier(vitalsNow.reading,testLoss())))
        LOGI("Cabin rehearsal: %s loss=x%d %s tick=%llu",*lamp==2?"dark":*lamp?"red":"normal",testLoss(),
             ac6::vitals::text(vitalsNow).data(),now);
}
void readVitals(){
    static ac6::vitals::Reader reader;
    static ac6::vitals::Log log;
    vitalsNow=reader.read(ac6::mem::process());
    if(const auto now=GetTickCount64();log.due(vitalsNow,now))
        LOGI("Vitals: %s tick=%llu",ac6::vitals::text(vitalsNow).data(),now);
}
// After Display::start, for the pair it began and before either of its eyes.
// The own AC as it was read for this pair, for the voice of a squad (stageCoop).
std::optional<ac6::VoiceDamage::Sample> healthNow;
void stageVitals(int64_t time,bool cinema){
    healthNow.reset();
    static ac6::vitals::Feed feed;
    static const bool enabled=[]{
        wchar_t option[2]{};
        const bool on=GetEnvironmentVariableW(L"AC6VR_CABIN_VITALS",option,2)!=1 || option[0]!=L'0';
        LOGI("Cabin vitals: enabled=%d",on);
        return on;
    }();
    if(!enabled) return;
    // Behind the pause menu of a squad the world runs on, and so do the hits: the red lamps and the noise in the voice, too.
    auto seen=sceneNow;
    seen.paused=seen.paused && !ac6::coopAir().worldRuns();
    const auto cabin=feed.step(ac6::vitals::view(time,cinema,vitalsNow,seen),
                               ac6::vitals::heavier(vitalsNow.reading,testLoss()));
    static bool dark=false;
    if(const bool down=cabin && cabin->down;down!=dark){
        dark=down;
        LOGI("Cabin vitals: blackout=%d",dark);
    }
    if(cabin) healthNow=ac6::vitals::frame<ac6::CabinDamage::Frame>(*cabin,time).health;
    if(cabin) display->updateLocalDamage(ac6::vitals::frame<ac6::CabinDamage::Frame>(*cabin,time));
}
// Always-on aim-facing movement (docs/locomotion_strafe.md): the body keeps
// facing the game's own aim, the left stick strafes. AC6VR_FACE_AIM=0 keeps the
// stock rule, =1 forces it on. Unset: on, except in the stock-strafe measurement.
void attachStrafe(){
    wchar_t option[2]{};
    const bool chosen=GetEnvironmentVariableW(L"AC6VR_FACE_AIM",option,2)==1 &&
                      (option[0]==L'0' || option[0]==L'1');
    const auto result=ac6::strafe::install();
    ac6::strafe::enable(result==ac6::strafe::Install::ok && (chosen ? option[0]==L'1' : !nativeStrafe));
    LOGI("Aim-facing movement: install=%s enabled=%d",ac6::strafe::name(result),ac6::strafe::enabled());
    // Pictures of a shot-down AC in the background AC TEST. Off without its environment variables.
    if(acTestOperation && result==ac6::strafe::Install::ok) ac6::downed::attachTrial([](const char* text){LOGI("%s",text);});
    if(acTestOperation && result==ac6::strafe::Install::ok) ac6::coopdown::attachTrial([](const char* text){LOGI("%s",text);});
    if(acTestOperation && result==ac6::strafe::Install::ok) ac6::coopfoes::attachReactionTrial([](const char* text){LOGI("%s",text);});
}
// The COOP rows of the garage menu (coop_squad_rows.hpp) and the lobby behind them (coop_lobby_room.hpp).
// kCoopRows: they are there from the start, with the lobby over Steam (coop_squad_steam.hpp) behind them. Nothing is made or sent
// before the pilot chooses HOST or accepts an invitation. AC6VR_COOP_ROW=0 takes them away, and a run by a script has none:
// it finds the rows of the menu by their position. Everything else of the co-op comes with being in a room.
// AC6VR_COOP_ROW=1    shows them all the same. Behind them, only with its own variable:
// AC6VR_COOP_MOCK=1   a lobby without Steam (coop_lobby_mock.hpp), to check the screens on one PC
// AC6VR_COOP_STEAM=1  the lobby over Steam
// AC6VR_COOP_SORTIE=1 with the lobby without Steam: everybody READY starts the chosen mission; =9100 starts AC TEST, any other four digits that mission, whatever was chosen
// The AC TEST and picture driven runs find their rows by position.
ac6::steamsquad::SteamSquad* steamSquad=nullptr;       // never destroyed
void closeLobby(){
    if(!steamSquad) return;
    const bool in=steamSquad->room()!=0,runs=ac6::steamsquad::runs();
    if(runs) steamSquad->close();
    LOGI("Co-op: the game closes, in a lobby=%d, Steam there=%d",in,runs);
}
bool squadRuns=false;                                  // this PC has been in a lobby since the start, see flySquad()
ac6::coopnative::LobbySource* lobbyRows=nullptr;       // the same one, or the lobby without Steam
struct LobbyShown {bool menu{};std::optional<ac6::coopnative::Row> cursor;bool top{},update{},extra{};} lobbyShown;  // of the present that is under way
bool optionSet(const wchar_t* name){
    wchar_t option[2]{};
    return GetEnvironmentVariableW(name,option,2)==1 && option[0]==L'1';
}
// A part that is on from the start has been taken out for a comparison.
bool optionClear(const wchar_t* name){
    wchar_t option[2]{};
    return GetEnvironmentVariableW(name,option,2)==1 && option[0]==L'0';
}
// A run by a script or with a squad that is not there: no microphone, and nothing of the pilot's own settings.
bool voiceAlone(){
    static const bool yes=acTestOperation || optionSet(L"AC6VR_COOP_MOCK") || optionSet(L"AC6VR_QUIET");
    return yes;
}
void readOwnVoice(){
    static const bool read=(voiceAlone() || (ac6::ownVoice()=ac6::OwnVoiceFile(std::filesystem::path(folder)/L"AC6VR.voice.ini"),true));
    (void)read;
}
// For who reads the logs of two PCs side by side (coop_record.hpp). Everything is written down here only, nothing is sent.
uint64_t recordRoom=0;                                         // the last lobby: its mark stays while the host is away
unsigned recordTag(uint64_t pilot){return ac6::cooprecord::tag(recordRoom,pilot);}
uint64_t recordClock(){return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());}
void recordLobby(uint64_t now){
    namespace cr=ac6::cooprecord;
    if(!steamSquad) return;
    static cr::Due due;
    const uint64_t room=steamSquad->room();
    if(room) recordRoom=room;
    if(due.step({room,room?steamSquad->self():0,room?steamSquad->leader():0,room?steamSquad->members():std::vector<uint64_t>{}},now)){
        std::string with;
        char part[8];
        const auto all=room?steamSquad->members():std::vector<uint64_t>{};
        ac6::crashnote::scene.crew=room?int(all.size())+1:0;
        for(const auto id:all){snprintf(part,sizeof(part),"%s%04X",with.empty()?"":",",cr::tag(room,id));with+=part;}
        SYSTEMTIME t{};
        GetSystemTime(&t);
        LOGI("Co-op record: mark=%06X me=%04X host=%04X with=%s members=%u utc=%04u-%02u-%02uT%02u:%02u:%02u.%03uZ clock=%llu tick=%llu link=%u relay=%d",
             cr::mark(room),cr::tag(room,steamSquad->self()),cr::tag(room,steamSquad->leader()),with.empty()?"none":with.c_str(),room?unsigned(all.size())+1:0u,
             t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,t.wMilliseconds,recordClock(),now,unsigned(ac6::steamsquad::kVersion),steamSquad->relay());
    }
    static std::map<uint64_t,ac6::steamsquad::SteamSide::Wire::Is> known;
    static uint64_t looked=0,said=0;
    if(now-looked<500) return;
    looked=now;
    // Who sits where, by the host's list, and what this PC has for its own READY: why nobody goes out.
    {
        struct Sat {
            std::vector<ac6::lobby::Seat> seats;
            bool can{},ready{},parts{};
            int mission{},phase{};
            bool operator==(const Sat&) const=default;
        };
        static Sat sat;
        const auto& hall=steamSquad->desk().lobby();
        Sat is;
        if(room) is={hall.seats(),hall.canReady(),hall.isReady(),hall.wearing().has_value(),int(hall.table_().mission),int(hall.table_().phase)};
        if(is!=sat){
            sat=is;
            LOGI("Co-op seats: %u, READY possible=%d on=%d own parts known=%d mission=%d phase=%d",unsigned(is.seats.size()),is.can,is.ready,is.parts,is.mission,is.phase);
            for(const auto& s:is.seats) LOGI("Co-op seat: %04X ready=%d linked=%d silent=%d place=%d in its save=%d crew=%d",
                                             recordTag(s.id),s.ready,s.linked,s.silent,int(s.place),int(s.stand),s.crew);
        }
    }
    const bool all=now-said>=10000;
    if(all) said=now;
    std::map<uint64_t,ac6::steamsquad::SteamSide::Wire::Is> here;
    for(const auto& w:steamSquad->wires()){
        here[w.peer]=w.is;
        const auto was=known.find(w.peer);
        if(!all && was!=known.end() && was->second==w.is) continue;
        LOGI("Co-op link: %04X ready=%d state=%d end=%d ping=%d arrives=%.2f/%.2f host=%d friend=%d line=%d theirs=%d seen=%d other version=%d greeted=%u sent=%u refused=%u heard=%u relay=%d",
             recordTag(w.peer),w.is.theirs && w.is.seen,w.is.state,w.is.end,w.ping,double(w.near_),double(w.far_),w.is.host,w.is.friendly,w.is.linked,w.is.theirs,w.is.seen,
             w.is.foreign,w.greeted,w.sent,w.refused,w.heard,steamSquad->relay());
    }
    for(const auto& [id,is]:known) if(!here.contains(id)) LOGI("Co-op link: %04X gone",recordTag(id));
    known=std::move(here);
}
// In a mission: the own place as the friends are told it, and what is known of every friend, every five seconds and whenever
// a friend's AC comes, goes or does not come.
void recordFlight(ac6::cooppartner::Squadron& acs,int mission,uint64_t load,bool playing,bool say,uint64_t now){
    using Stage=ac6::cooppartner::Squadron::Stage;
    static std::map<uint64_t,int> known;
    static uint64_t looked=0;
    if(!say && now-looked<500) return;
    looked=now;
    const auto& m=ac6::mem::process();
    if(say){
        const auto at=acs.own().value_or(ac6::mem::Vec3{NAN,NAN,NAN});
        const auto o=ac6::coopplace::Origin(m).map({});
        LOGI("Co-op place: %04X at=%.1f,%.1f,%.1f origin=%.0f,%.0f,%.0f origin known=%d mission=%d load=%llu plays=%d clock=%llu",recordTag(steamSquad->self()),
             double(at.x),double(at.y),double(at.z),double(o.x),double(o.y),double(o.z),!ac6::coopplace::moves(m),mission,load,playing,recordClock());
    }
    std::map<uint64_t,int> here;
    for(const auto id:steamSquad->others()){
        const auto r=acs.report(id);
        const int is=r?int(r->stage):steamSquad->parts(id)?-2:-1;
        here[id]=is;
        const auto was=known.find(id);
        if(!say && was!=known.end() && was->second==is) continue;
        if(!r){LOGI("Co-op pilot: %04X not taken along: its parts are known=%d",recordTag(id),is==-2);continue;}
        const ac6::mem::Vec3 none{NAN,NAN,NAN};
        const auto told=r->told.value_or(none),at=r->here.value_or(none);
        LOGI("Co-op pilot: %04X %s mission=%d quiet=%lld lag=%+.0f behind=%.0f packets=%u lost=%u late=%u told=%.1f,%.1f,%.1f here=%.1f,%.1f,%.1f off=%.2f ap=%d paint=%d clock=%llu unplaced=%u",
             recordTag(id),acs.name(Stage(is)),r->mission,(long long)r->quiet,r->lag.value_or(0),r->behind,r->count.packets,r->count.lost,r->count.late,
             double(told.x),double(told.y),double(told.z),double(at.x),double(at.y),double(at.z),double(acs.drift(id).value_or(-1.f)),r->ap,int(acs.painted(id)),recordClock(),r->unplaced);
    }
    while(const auto s=acs.asleep())
        LOGI("Co-op pilot: %04X was not updated by the game any more, made again time=%u stands=%d rate=%d every=%d fixed=%02X marks=%02X state=%u flags=%02X handle=%llX was=%llX clock=%llu",recordTag(s->id),s->times,
             s->stands,s->rate,s->every,s->fixed,s->marks,s->state,s->flags,(unsigned long long)s->handle,(unsigned long long)s->was,recordClock());
    known=std::move(here);
}
constexpr bool kCoopRows=true;   // from the start: the lobby was right over the real Steam (12-25 15:10)
// A run by a script, whatever its mode (tools/Launcher.cs, queue_run.py): it never opens a lobby over Steam by itself.
bool scripted(){return voiceAlone() || optionSet(L"AC6VR_GARAGE_TEST") || optionSet(L"AC6VR_BACKGROUND") || optionSet(L"AC6VR_SILENT_RUN");}
void placeCoopRow(HWND window){
    using namespace ac6::coopnative;
    static const auto option=[](const wchar_t* name){
        wchar_t value[2]{};
        return GetEnvironmentVariableW(name,value,2)==1 && value[0]==L'1';
    };
    static const bool player=kCoopRows && !scripted() && !optionClear(L"AC6VR_COOP_ROW");
    static const bool enabled=player || option(L"AC6VR_COOP_ROW"),mock=option(L"AC6VR_COOP_MOCK"),
                      steam=!mock && (option(L"AC6VR_COOP_STEAM") || (player && !optionClear(L"AC6VR_COOP_STEAM")));
    static const bool said=(LOGI("Garage COOP: row=%d %s",enabled,!enabled?"(a run by a script, or AC6VR_COOP_ROW=0)":mock?"without Steam":steam?"over Steam":"without a lobby"),true);
    (void)said;
    if(!enabled) return;
    static NativeRow row;
    static NativeRow::Status last;
    static Presses presses;
    static const View none;
    // Never destroyed: Steam may be shut down before the add-on is, and ends the lobby itself.
    static ac6::coopsortie::Journey* trip=nullptr;  // the way out of the garage, and into the first mission from its beginning; both on the game's thread
    const auto view=[]()->const View&{return lobbyRows?lobbyRows->desk().view():none;};
    const auto& m=ac6::mem::process();
    const auto ms=GetTickCount64();
    const int updateState=status.values && !scripted()?InterlockedCompareExchange(status.values+6,0,0):0;
    const bool offered=updateState>0 && updateState!=ac6::garageupdate::Applied;
    const auto now=row.tick(m,ms,view(),sceneNow.known && sceneNow.mission.value_or(0)==ac6::start::garage,offered);
    if(now!=last){
        last=now;
        LOGI("Garage COOP rows: %s texts=%u/%u",now.state==NativeRow::State::Placed?"placed":
             now.state==NativeRow::State::Refused?"refused, stock menu kept":"waiting",now.texts,NativeRow::kTexts);
    }
    const bool placed=now.state==NativeRow::State::Placed;
    if(trip){
        using ac6::coopsortie::Where;
        static auto was=Where::Garage;
        const auto& s=sceneNow;
        trip->watch({s.known?std::optional(!s.loading && s.mission.value_or(0)==ac6::start::garage):std::nullopt,
                     s.known?s.mission.value_or(-1):-1,s.loading,s.known && !s.scene && !s.cut && s.control,
                     s.loading && ac6::cooptitle::titles(ac6::cooptitle::windows(m))},ms);
        if(const auto at=trip->where();at!=was){
            was=at;
            static const char* names[]{"in the garage","asking for the sortie","out","at the title","in the first mission","in the first mission, in a load or a film"};
            LOGI("Garage COOP: this PC is %s",names[int(at)]);
        }
        atTitle=was==Where::Title;
        ac6::coopAir().begin(trip->begins());
        static ac6::coopsortie::Again::Told begun;
        if(const auto t=trip->tellAgain();t!=begun){
            begun=t;
            LOGI("Garage COOP: the first mission asked to begin again %u times, answer=%d (-1 none yet, 0 no, 1 yes, 2 not asked: another world or another mission)",t.asked,t.said);
        }
        static ac6::coopsortie::Trip::Told told;
        if(const auto t=trip->tell();t!=told){
            told=t;
            LOGI("Garage COOP: sortie asked for %u times, mission=%d answer=%d (-1 none yet, 0 not taken, 1 goes, 2 another one was under way, 3 not to be read) before=%d not from here=%d",
                 t.asked,t.mission,t.said,t.before,t.denied);
        }
    }
    if(placed && !lobbyRows && (mock || steam)){
        const auto names=[&m](int32_t id){return missionName(m,id);};
        const auto gear=[&m]()->std::optional<ac6::lobby::Gear>{
            const auto parts=ac6::cooppartner::Parts::own(m);
            return parts?std::optional(ac6::steamsquad::gearOf(parts->id)):std::nullopt;
        };
        if(!trip){
            const auto start=ac6::coopsortie::gameStart(m);
            const auto again=ac6::coopsortie::Again::game(m);
            trip=new ac6::coopsortie::Journey(start,again);
            const bool attached=ac6::attachCoopAir();
            if(attached){
                ac6::coopGarageWork=+[]{trip->work(ac6::mem::process());};
                ac6::coopGameWork[3]=+[]{trip->workOut(ac6::mem::process());};
            }
            const auto marks=ac6::coopsortie::Marks::read(m);
            LOGI("Garage COOP: begin again=%d",again!=nullptr);
            LOGI("Garage COOP: sortie function=%d attached=%d missions=%zu open=%zu done=%zu",bool(start),attached,marks?marks->rows.size():0,
                 marks?marks->count(marks->kOpen):0,marks?marks->count(marks->kDone):0);
        }
        if(mock){
            wchar_t text[8]{};
            const auto n=GetEnvironmentVariableW(L"AC6VR_COOP_SORTIE",text,8);
            const int32_t only=n==4?_wtoi(text):0;             // 9100: AC TEST
            const bool any=n==1 && text[0]==L'1';
            lobbyRows=new MockLobby(names,gear,[only,any](int32_t id){return (only>0 || any) && trip->ask(only>0?only:id);},[]{return trip->where();});
        }
        else if(auto real=ac6::steamsquad::attach(window,gear,names)){
            lobbyRows=steamSquad=real.release();
            steamSquad->travels([](int32_t id){return trip->ask(id);},[]{return trip->where();},[](int32_t id){
                using ac6::coopsortie::Marks;
                using ac6::lobby::Stand;
                // At the title no save is read yet. In the first mission of a new one there are no marks before it is won: the game says
                // itself whether this is a replay.
                const auto at=trip->where();
                if(at==ac6::coopsortie::Where::Title) return Stand::Unknown;
                if(at==ac6::coopsortie::Where::Own || at==ac6::coopsortie::Where::Busy) return ac6::coopsortie::replays(ac6::mem::process())?Stand::Done:Stand::Next;
                const auto marks=Marks::read(ac6::mem::process());
                return !marks?Stand::Unknown:marks->next(id)?Stand::Next:marks->has(id,Marks::kDone)?Stand::Done:Stand::Locked;
            });
            steamSquad->paints([]{return ac6::cooppartner::Paint::own(ac6::mem::process());});
#if __has_include("voice_memory.hpp")
            const auto kept=ac6::ownVoice().now();
            auto& hall=lobbyRows->desk().lobby();
            hall.sound(hall.pilot(),{kept.percent/10,kept.muted});
#endif
            LOGI("Garage COOP: the lobby uses Steam");
        }
        else if(steam){
            static uint64_t next=ms+5000;
            static unsigned told=0;
            static std::string why;
            if(ms>=next && told<20){
                next=ms+5000;
                if(auto is=ac6::steamsquad::lacking();is!=why){++told;why=std::move(is);LOGW("Garage COOP: no lobby over Steam yet: %s",why.c_str());}
            }
        }
    }
    const auto open=placed?lists(m):decltype(lists(m)){};
    const bool garage=!open.empty() && open[0].kind==List::Kind::Rail;
    const auto cursor=garage && open.size()>1?focus(open):std::nullopt;
    static bool wasOurs=false;
    const bool ours=cursor.has_value();
    lobbyShown={garage && std::all_of(open.begin()+1,open.end(),[](const List& l){return l.kind==List::Kind::Group;}),cursor,garage && open.size()==1,garage && open[0].caption==kUpdateId,row.updateRow()};
    if(lobbyRows){
        auto& desk=lobbyRows->desk();
        auto& hall=desk.lobby();
        desk.mutes(ac6::lobbyMute());                          // MUTE ALL: the same one as the button in the cockpit
        // The host's choice of the difficulty is as it was left the last time. Not in a run by a script or with the pretended
        // squad. It comes before the first look at the squad: an invitation may make a guest of this PC, who has no choice,
        // and until it was taken nothing is kept.
        static const auto chosen=voiceAlone()?nullptr:std::make_unique<ac6::coopnative::ScaleFile>(std::filesystem::path(folder)/L"AC6VR.coop.ini");
        static bool begun=false;
        if(chosen && !begun) begun=hall.scale(chosen->start());
        lobbyRows->tick(ms,garage,garage && !lobbyShown.menu);
        static const bool remembers=(voiceAlone() || (ac6::friendVoices()=ac6::FriendVoices(std::filesystem::path(folder)/L"AC6VR.friends.ini"),true));
        (void)remembers;
        if(ac6::friendVoices().step(hall,hall.members())) LOGI("Garage COOP: how loud each friend is heard is kept");
        if(begun && chosen->step(hall.wantsScale())) LOGI("Garage COOP: difficulty by the number of pilots=%d is kept (0 off, 1 more and stronger, 2 stronger)",int(hall.wantsScale()));
        if(wasOurs && !ours) desk.away(); // no page stays open behind the player's back
        // Left and right in the list of the volumes: the pad's, which the game does not get meanwhile, or the keyboard's.
        static Nudge nudge;
        const bool turns=cursor && desk.turns(*cursor),sound=turns && lineAt(*cursor,desk.view()).has_value();   // or the host's choice of the difficulty
        static const bool alone=mock && option(L"AC6VR_COOP_SIDES"); // without a hand: right for 1.2 s, then left for 0.6 s, the way of the VR pad
        if(alone){
            static ULONGLONG since=0;
            const auto t=since && sound?ms-since:0;
            if(sound!=(since!=0)){since=sound?ms:0;if(!sound) publishPad(nullptr);}
            XINPUT_GAMEPAD hand{};
            hand.wButtons=t>=1000 && t<2200?XINPUT_GAMEPAD_DPAD_RIGHT:t>=2600 && t<3200?XINPUT_GAMEPAD_DPAD_LEFT:0;
            if(sound) publishPad(&hand);
        }
        const auto pad=padSides(turns);
        const bool front=turns && GetForegroundWindow()==window;
        const int step=nudge.step(turns,(pad && pad->left) || (front && (GetAsyncKeyState(VK_LEFT)&0x8000)),
                                  (pad && pad->right) || (front && (GetAsyncKeyState(VK_RIGHT)&0x8000)),ms);
        if(step && desk.side(step,*cursor) && alone && sound) LOGI("Garage COOP: volume %d %%",desk.view().lines[*lineAt(*cursor,desk.view())].sound.steps*10);
        // The voice reads this whenever it likes, in the garage, in AC TEST and in a mission (coop_lobby_voice.hpp).
        // The mute of the own row and COM in the cabin are one switch.
        static ac6::TwoHandled com(!ac6::ownVoice().now().muted);
        const auto own=[&]{return !hall.sound(hall.pilot()).muted;};
        if(com.step(own(),display?std::optional(display->radio().enabled):std::nullopt)!=own()) hall.mute(hall.pilot());
        if(display) display->radio().set(com.on);
        ac6::lobbyVoice().put(hall.voice());
        // One line per change, without names: where a lobby of two PCs stops when it does.
        const auto& s=desk.view();
        size_t ready=0;
        for(const auto& p:s.lines) ready+=p.ready;
        const std::array<int,10> is{int(s.role),int(s.lines.size()),steamSquad?int(steamSquad->reached()):0,int(ready),int(s.phase),!s.mission.empty(),
            int(s.note),int(s.page),int(hall.place()),int(hall.crew())};
        static std::array<int,10> was{};
        if(is!=was){
            was=is;
            LOGI("Garage COOP lobby: role=%d members=%d connected=%d ready=%d phase=%d mission=%d note=%d page=%d place=%d crew=%d",
                 is[0],is[1],is[2],is[3],is[4],is[5],is[6],is[7],is[8],is[9]);
        }
        // What Steam answered, numbers only (SteamSide::Trace).
        if(steamSquad){
            static ac6::steamsquad::SteamSide::Told told;
            if(const auto& t=steamSquad->trace();told.step(t,ms)){
                LOGI("Garage COOP Steam: made=%d entered=%d hello=%d refused=%d session=%d invitations=%u joins=%u friends in the game=%u their rooms=%u shown=%u other version=%u unread=%u opens=%u marked=%d enters=%u friends=%u unasked=%u version there=%u",
                     t.made,t.entered,t.hello,t.refused,t.state,t.invites,t.joins,t.playing,t.rooms,t.shown,t.other,t.unread,t.opens,t.marked,t.enters,t.friends,t.unasked,t.version);
            }
        }
    }
    recordLobby(ms);
    wasOurs=ours;
    if(!placed) return;
    show(m,open,view());
    presses.question(row.asks());
    presses.watch(m,open,view());
    static std::pair<unsigned,unsigned> asked{};               // questions before a lobby is left, and rows that left without one
    if(const std::pair<unsigned,unsigned> is{press::asked.load(),press::unknown.load()};is!=asked){asked=is;LOGI("Garage COOP: asked before leaving=%u, left without a question=%u",is.first,is.second);}
    static unsigned held=0;
    if(const auto n=presses.watched();n!=held){held=n;LOGI("Garage COOP: %u sorties of the game's own menu do nothing now",n);}
    if(presses.barred() && lobbyRows){
        lobbyRows->desk().lobby().barred();
        LOGI("Garage COOP: a sortie of the game's own menu was pressed in the lobby, nothing done");
    }
    while(const auto pressed=presses.take()){
        const bool done=lobbyRows && (pressed->mission?lobbyRows->desk().mission(pressed->mission,pressed->row):lobbyRows->desk().press(pressed->row));
        LOGI("Garage COOP pressed: row=%u mission=%d done=%d members=%zu",unsigned(pressed->row),pressed->mission,done,view().lines.size());
    }
}
// The lobby's list beside those rows, in the finished picture: the monitor and the headset show the same garage.
void drawLobby(const Dx12Frame& f,api::color_space space){
    using namespace ac6::coopnative;
    using Light=LobbyDraw::Light;
    static LobbyPanel panel;
    static bool told=false;
    if(!lobbyRows || !lobbyShown.menu || !LobbyPanel::shown(lobbyRows->desk().view()) || lobbyDraw.failed()) return;
    const auto light=space==api::color_space::hdr10_pq?Light::Pq:space==api::color_space::extended_srgb_linear?Light::Linear:Light::Srgb;
    auto ear=ac6::lobbyEar().get();
    if(!steamSquad && ear.mic==ac6::LobbyEar::Mic::Closed) ear.mic=ac6::LobbyEar::Mic::Open;  // the lobby without Steam: as it will look
    const bool ok=panel.render({lobbyRows->desk().view(),lobbyShown.cursor,ear,japanese(ac6::mem::process())}) &&
                  lobbyDraw.draw(f.queue,f.backBuffer,light,panel.pixels().data(),panel.drawn(),{LobbyPanel::kLeft,LobbyPanel::kTop,LobbyPanel::kWidth,LobbyPanel::kHeight});
    if(!told){
        told=true;
        LOGI("Garage COOP: the lobby's list drawn=%d in %ux%u format=%u light=%d",ok,f.width,f.height,unsigned(f.format),int(light));
    }
}
// The controlled AC's own arms (ac6_arms_hook.hpp, docs/body_camera.md "腕の骨"). Nothing is
// written until a traced arm asks for it. AC6VR_ARM_TRACE=0 leaves the game's arms alone.
void attachArms(){
    wchar_t option[2]{};
    LOGI("Weapon hold: install=%s",ac6::weaponhold::name(ac6::weaponhold::install()));     // also for the dark cabin, without any trace
    if(GetEnvironmentVariableW(L"AC6VR_ARM_TRACE",option,2)==1 && option[0]==L'0'){LOGI("Arm trace: off");return;}
    LOGI("Arm trace: install=%s",ac6::arms::name(ac6::arms::install()));
}
armtrace::Solo soloArms;
// After Exchange::finish, before Exchange::request.
void moveArms(){
    ac6::arms::mailbox().put(soloArms.order(ac6::arms::clockNow()));
    soloArms.prepare();
}
// After Exchange::request, for the pair that was just begun. A co-op sortie stages its own.
void stageArms(XrTime time){
    const auto& m=mem::process();
    const auto player=mem::localPlayer(m);
    const armtrace::Solo::Game game{player,player && mem::padDriven(m,mem::chrCtrl(m,player)).value_or(false),
                                    player && ac6::weaponhold::working()};
    const bool staged=soloArms.stage(time,game,ac6::arms::mailbox().look());
    static int logged=-1;
    static unsigned lines=0;
    const int state=int(staged)|int(game.control)<<1|int(game.weaponsKnown)<<2;
    if(state!=logged && lines<200){
        logged=state;
        ++lines;
        LOGI("Arm trace: available=%d control=%d weapons=%d",staged,game.control,game.weaponsKnown);
    }
}
// AC6VR_TEST_ARMS=1, AC TEST only: moves the arms without a headset, 3 s raise and wave the
// left one, 3 s the right one, 3 s both to the side, 3 s the game's own animation.
void rehearseArms(){
    static const bool on=[]{
        wchar_t option[2]{};
        return (acTestOperation || optionSet(L"AC6VR_COOP_MOCK")) && GetEnvironmentVariableW(L"AC6VR_TEST_ARMS",option,2)==1 && option[0]==L'1';
    }();
    // Only while the sortie is recorded: arms moving behind the garage menu stop the menu route ("unstable target").
    // From the lobby of the check without Steam: only while the pilot has the AC, in AC TEST.
    if(!on || (acTestOperation?!operationRecord.running(GetTickCount64()):
               !(sceneNow.known && !sceneNow.loading && sceneNow.control && sceneNow.mission.value_or(0)==9100))) return;
    namespace arms=ac6::arms;
    static const auto start=arms::clockNow();
    static int logged=-1;
    const auto now=arms::clockNow();
    const auto seen=arms::mailbox().look();
    const float t=float(now-start)*1.e-9f;
    const int stage=int(t/3)%4;
    const float wave=std::sin(t*armtrace::pi);
    const auto raised=arms::degrees(25,88,-12+24*wave,100),side=arms::degrees(29,20,0,30);
    arms::Order order{seen.generation,now,stage==0?1u:stage==1?2u:stage==2?3u:0u,{stage<2?raised:side,stage<2?raised:side}};
    arms::mailbox().put(order);
    if(stage==logged) return;
    logged=stage;
    LOGI("Arm rehearsal: stage=%d driven=%u known=%d/%d weight=%.2f/%.2f tick=%llu",stage,order.driven,
         seen.valid[0],seen.valid[1],double(seen.weight[0]),double(seen.weight[1]),GetTickCount64());
}
// AC6VR_TEST_WEAPON_HOLD=1, AC TEST only: the weapons as usual for 4 s, held for 4 s, and so on,
// while the pad plan keeps the triggers down.
void rehearseHold(){
    static const bool on=[]{
        wchar_t option[2]{};
        return acTestOperation && GetEnvironmentVariableW(L"AC6VR_TEST_WEAPON_HOLD",option,2)==1 && option[0]==L'1';
    }();
    const auto now=GetTickCount64();
    if(!on || !operationRecord.running(now)) return;
    static const auto start=now;
    static int logged=-1;
    const int stage=int((now-start)/4000);
    ac6::weaponhold::want(stage%2!=0);
    if(stage==logged) return;
    logged=stage;
    const auto& s=ac6::weaponhold::state();
    LOGI("Weapon hold rehearsal: held=%d working=%d questions=%llu stopped=%llu tick=%llu",stage%2,
         ac6::weaponhold::working(),s.questions.load(),s.stopped.load(),now);
}
// shareMission() keeps it. The number of a load is never one of an earlier run of the game: the friends know those (SharedDamage).
ac6::progress::Watch missionWatch{uint32_t(std::time(nullptr))};
// Two ask for the game's own reactions: SameFoes in the update of the own AC, a friend's AC in its own. One at a time.
std::mutex askingReactions;
// The same enemies on all PCs of a sortie (coop_foes_link.hpp): their AP, their shields and where they are.
// Only in a sortie with friends; alone nothing is read or written. AC6VR_COOP_SAME=0: every PC has its own, to compare.
struct SameFoes {
    ac6::coopfoes::FoeLink link;
    ac6::coopfoes::MindLink minds;
    // As for the ACs of the friends: GetTickCount64() goes on in steps of up to 16 ms.
    [[nodiscard]] static uint64_t flightClock(){return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());}
    ac6::coopfoes::LeadLink flights{&flightClock};
    [[nodiscard]] static bool wanted(){
        static const bool on=[]{
            wchar_t option[2]{};
            const bool yes=!(GetEnvironmentVariableW(L"AC6VR_COOP_SAME",option,2)==1 && option[0]==L'0');
            LOGI("Co-op same enemies: on=%d",yes);
            return yes;
        }();
        return on;
    }
    // Whether an enemy fights, searches or rests is made as on the leader's PC, for those whose AI this PC has stopped:
    // there a written one stays (fit-foes-3, 12-23). AC6VR_COOP_MINDS=0: the differences are only counted.
    [[nodiscard]] static bool writesMinds(){
        static const bool on=[]{wchar_t option[2]{};return !(GetEnvironmentVariableW(L"AC6VR_COOP_MINDS",option,2)==1 && option[0]==L'0');}();
        return on;
    }
    // How long next to nothing fills a gauge after a stagger, now (guardMs). AC6VR_COOP_GUARD=0: it fills as ever.
    [[nodiscard]] static uint64_t guardNow(int32_t mission){
        static const bool on=!optionClear(L"AC6VR_COOP_GUARD");
        return on?ac6::coopfoes::guardMs(ac6::coopfoes::Trial::pilotsIn(mission,ac6::coopfighters::able())):0;
    }
    // Enemies are flown by the leader's PC (coop_foes_lead.hpp): those of the table there. AC6VR_COOP_LEAD=1: all ACs, 2: all bosses, too, 3: those near the squad, too.
    // AC6VR_COOP_LEAD=0, or lead=0 in the AC6VR.coop.ini of the leader's PC: none, and each PC has its own (FoeLink puts them near the leader's).
    [[nodiscard]] static bool leadsFlight(){
        static const bool on=[]{
            const bool yes=!optionClear(L"AC6VR_COOP_LEAD") && ac6::coopnative::ScaleFile::leads(std::filesystem::path(folder)/L"AC6VR.coop.ini");
            LOGI("Co-op enemies: flown by this PC when it leads=%d",yes);
            return yes;
        }();
        return on;
    }
    [[nodiscard]] static unsigned everyFlight(){
        static const unsigned all=[]{wchar_t option[2]{};return GetEnvironmentVariableW(L"AC6VR_COOP_LEAD",option,2)==1 && option[0]>=L'1' && option[0]<=L'3'?unsigned(option[0]-L'0'):0u;}();
        return all;
    }
    [[nodiscard]] static bool anyFlight(){return everyFlight() || !ac6::coopfoes::kLed.empty();}
    // The ACs that were made here are not drawn with the piece of the map they came out on: it may go before they do (BACKLOG 208).
    static void keepDrawn(const ac6::mem::Memory& m,const std::vector<uint64_t>& mates,std::span<const ac6::coopfoes::Reinforcements::Replica> copies){
        if(mates.empty() && copies.empty()) return;
        static const auto game=[&]{const auto c=ac6::coopscene::gameCalls(m);LOGI("Co-op scene: the ACs of friends are drawn with the own one=%d",bool(c));return c;}();
        if(!game) return;
        for(const auto chr:ac6::coopfoes::charactersOf(m,ac6::coopfoes::creatorSet(m))){
            const auto h=ac6::mem::getOr(m,chr+ac6::coopfoes::off::Chr_Handle,ac6::mem::kNoHandle);
            const bool mate=std::find(mates.begin(),mates.end(),h)!=mates.end();
            if((mate || std::any_of(copies.begin(),copies.end(),[&](const auto& c){return c.handle==h;})) && ac6::coopscene::keep(m,chr,game)) LOGI("Co-op scene: %s changed over",mate?"the AC of a friend":"a copy");
        }
    }
    // What the presented frame knows. `load` 0: in the garage, in a scene, or while something loads.
    void frame(int32_t number,uint32_t load,bool leads,std::vector<uint64_t> handles,std::vector<ac6::coopfoes::LeadLink::Pilot> all,int32_t round=0){
        const std::scoped_lock hold(guard);
        mission=number;loaded=load;leader=leads;attempt=round;friends=std::move(handles);pilots=std::move(all);
    }
    // On the game's thread, after the copies have been made.
    void update(const ac6::mem::Memory& m,const ac6::coopfoes::Trial& trial,uint64_t now){
        std::unique_lock hold(guard);
        const auto with=friends;
        const auto fighters=pilots;
        const auto round=attempt;
        // The game's own reaction where a friend has made it stagger. Off until it has been seen to work (fit-foes-5).
        static int hooked=-1;                              // -1: no sortie with friends yet
        if(hooked<0 && loaded) hooked=optionSet(L"AC6VR_COOP_REACTION") && ac6::coopfoes::installReactions();
        const bool reacts=hooked>0;
        if(reacts){const std::scoped_lock turn(askingReactions);ac6::coopfoes::reactions().forget(now);}
        ac6::coopfoes::FoeLink::Frame f{mission,loaded,leader,with,trial.copies(),ac6::coopscript::scriptHelp().behind(now),ac6::coopfoes::seenHits(),
                                              [&](const ac6::coopfoes::Foe& foe){return trial.factor(foe);},[&](const ac6::coopfoes::Foe& foe){return trial.waits(foe);},
                                              reacts?std::function<bool(const ac6::coopfoes::Foe&)>([&m](const ac6::coopfoes::Foe& foe){const std::scoped_lock turn(askingReactions);return ac6::coopfoes::staggerHere(m,foe);}):nullptr,
                                              anyFlight()?std::function<bool(uintptr_t)>([this](uintptr_t c){return flights.flies(c);}):nullptr,
                                              mission!=ac6::coopscript::WormRadio::kMission?nullptr:std::function<bool(const ac6::coopfoes::Foe&)>([&m,now,load=loaded](const ac6::coopfoes::Foe& foe){
                                                  return foe.kind.model==ac6::coopscript::WormRadio::kWorm && ac6::coopscript::wormRadio().holds(m,foe.chr,load,now);}),
                                              guardNow(mission),ac6::coopfoes::friendPart(ac6::coopfoes::Trial::pilotsIn(mission,ac6::coopfighters::able()))};
        f.self=fighters.empty()?0:fighters.front().id;
        hold.unlock();
        keepDrawn(m,with,trial.copies());
        if(anyFlight()) flights.update(m,{f.mission,f.load,f.leader,f.copies,fighters,[&](const ac6::coopfoes::Foe& foe){return f.leader && !leadsFlight()?ac6::coopfoes::Rank::No:ac6::coopfoes::rankOf(f.mission,foe.kind,everyFlight());},false,round},flightClock());
        if(f.load) link.update(m,f,now);
        minds.update(m,{f.mission,f.load,f.leader,f.copies,writesMinds()},now);
    }
private:
    std::mutex guard;
    int32_t mission{};
    uint32_t loaded{};
    bool leader{};
    int32_t attempt{};                                     // which try of the squad it is (CatchUp::round), 0: not known
    std::vector<uint64_t> friends;                         // their ACs on this PC
    std::vector<ac6::coopfoes::LeadLink::Pilot> pilots;    // the same with their numbers, and the own one
} sameFoes;
// AC6VR_COOP_STRAIN=1 with AC6VR_COOP_PARTNER=2 and AC6VR_COOP_FOES=2s: the strain of the enemies and the guard after a stagger as
// with a friend, to see them on one PC. That pilot's hits are given back and nobody tells of them. Nothing is sent.
void echoFoes(uintptr_t partner,int mission,uint32_t load,bool out,bool say){
    const auto& m=ac6::mem::process();
    std::vector<uint64_t> handles;
    if(partner) if(const auto h=ac6::mem::getOr(m,partner+ac6::coopfoes::off::Chr_Handle,ac6::mem::kNoHandle);h!=ac6::mem::kNoHandle) handles.push_back(h);
    std::vector<ac6::coopfoes::LeadLink::Pilot> pilots{{1,ac6::mem::localPlayer(m)}};
    sameFoes.frame(mission,load,true,std::move(handles),std::move(pilots));
    const bool counts=ac6::coopfoes::watchHits(out);
    if(!say) return;
    const auto c=sameFoes.link.counts();
    LOGI("Co-op echo strain: foes=%u own hits=%u hits seen=%d changed=%u refused=%u guarded=%u for %llu ms",c.foes,c.hits,counts,c.strained,c.refused,c.guarded,SameFoes::guardNow(mission));
}
// Of every enemy: when it came out here, fell or went, and every five seconds how it stands. To lay the logs of the squad side by
// side (docs/coop_game_link.md, chapter 5). By its number on the map, +1 for a copy; no places of the map, a bug report holds none.
std::string foeName(const ac6::coopfoes::Key& k){
    char name[24];
    if(k.copy) snprintf(name,sizeof(name),"%u+%u",unsigned(k.original&0xFFFFF),k.copy); else snprintf(name,sizeof(name),"%u",unsigned(k.original&0xFFFFF));
    return name;
}
void recordFoes(bool say);
// AC6VR_COOP_ECHO_FELL=301,302 with the echo of the strain above: that pilot is far ahead and has brought these enemies of the map down
// before they come out here (coop_foes_link.hpp, EchoFell). Nothing without it.
void echoFell(int mission,uint32_t load,uint64_t now,bool say){
    static ac6::coopfoes::EchoFell fell([]{
        static wchar_t option[256]{};
        const auto n=GetEnvironmentVariableW(L"AC6VR_COOP_ECHO_FELL",option,256);
        return n && n<256?option:nullptr;
    }());
    if(!fell.any()) return;
    if(const auto b=fell.packet({mission,load},now,[]{return ac6::coopfoes::enemies(ac6::mem::process());})) (void)sameFoes.link.hear(2,false,*b,now);
    recordFoes(say);
}
void recordFoes(bool say){
    using News=ac6::coopfoes::FoeLink::News;
    for(const auto& n:sameFoes.link.news()){
        static constexpr const char* what[]{"out","gone","fell","follows","told from here"};
        const auto name=foeName(n.key);
        if(n.what==News::What::Fell) LOGI("Co-op enemy: %s fell by=%c",name.c_str(),n.hand);
        else if(n.what==News::What::Ended) LOGI("Co-op enemy: %s stood there with AP 0, ended",name.c_str());
        else if(n.what==News::What::Stays) LOGI("Co-op enemy: %s is still there 30 s after its end (%s)",name.c_str(),n.hand=='d'?"dead":"standing");
        else if(n.what==News::What::Follows) LOGI("Co-op enemy: %s follows %04X off=%.1f",name.c_str(),recordTag(n.by),double(n.off));
        else LOGI("Co-op enemy: %s %s ap=%d/%d npc=%d",name.c_str(),what[size_t(n.what)],n.ap,n.most,n.key.npc);
    }
    if(!say) return;
    std::map<ac6::coopfoes::Key,ac6::coopfoes::MindLink::Is> minds;
    for(const auto& is:sameFoes.minds.states()) minds[is.key]=is;
    const auto all=sameFoes.link.lines();
    std::string line;
    for(size_t i=0;i<all.size() && i<40;++i){
        const auto& e=all[i];
        char part[160],mind[24]="",by[64]="";
        if(const auto is=minds.find(e.key);is!=minds.end()){
            if(is->second.told<0) snprintf(mind,sizeof(mind)," m%u",is->second.state);
            else snprintf(mind,sizeof(mind)," m%u/%d%s",is->second.state,is->second.told,is->second.runs?"r":"");
        }
        if(e.tells) snprintf(by,sizeof(by)," me");
        else if(e.by) snprintf(by,sizeof(by)," %04X %.1f<%.1f %u+%u",recordTag(e.by),double(e.off),double(e.worst),e.moved,e.put);
        snprintf(part,sizeof(part),"%s%s %d/%d%s d%.0f%s",line.empty()?"":" | ",foeName(e.key).c_str(),e.ap,e.most,mind,double(e.d),by);
        line+=part;
        if(i%8==7 || i+1==all.size() || i==39){LOGI("Co-op enemies out: %s",line.c_str());line.clear();}
    }
}
// To and from the other pilots of the sortie, once per presented frame.
extern ac6::catchup::Live* catchUp;
void shareFoes(ac6::cooppartner::Squadron& acs,int mission,bool runs,bool say,uint64_t now){
    if(!SameFoes::wanted()) return;
    static const bool listens=(steamSquad->shared.push_back([](uint64_t id,std::span<const uint8_t> b){
        (void)sameFoes.link.hear(id,id==steamSquad->leader(),b,GetTickCount64());
        (void)sameFoes.minds.hear(id,id==steamSquad->leader(),b,GetTickCount64());
        (void)sameFoes.flights.hear(id,id==steamSquad->leader(),b,SameFoes::flightClock());
    }),true);
    (void)listens;
    const auto& m=ac6::mem::process();
    const auto all=steamSquad->others();
    static std::vector<uint64_t> were;
    for(const auto id:were) if(std::find(all.begin(),all.end(),id)==all.end()) sameFoes.link.forget(id);
    were=all;
    std::vector<uint64_t> handles;
    std::vector<ac6::coopfoes::LeadLink::Pilot> pilots{{steamSquad->self(),ac6::mem::localPlayer(m)}};
    for(const auto id:all) if(const auto c=acs.character(id)) if(const auto h=ac6::mem::getOr(m,c+ac6::coopfoes::off::Chr_Handle,ac6::mem::kNoHandle);h!=ac6::mem::kNoHandle){handles.push_back(h);pilots.push_back({id,c});}
    // The world stays the squad's as long as it has had a friend in it, also while nobody else is here. 0 while the next one loads.
    const auto here=missionWatch.now().loaded?missionWatch.now().load:0u;
    static uint32_t with=0;
    if(runs && !all.empty()) with=here;
    const bool counted=here && with==here;
    sameFoes.frame(mission,runs && counted?here:0,steamSquad->leader()==steamSquad->self(),std::move(handles),std::move(pilots),catchUp && runs && counted?catchUp->round(here):0);
    // Every pilot has a gauge of the strain of an enemy: what the friends' hits put into the own one (coop_foes_strain.hpp).
    // Every hit is counted as long as the mission has had a friend in it: whoever comes back gets what was done meanwhile.
    const bool counts=ac6::coopfoes::watchHits(counted);
    for(const auto& b:sameFoes.link.packets(here,now)) for(const auto id:all) (void)steamSquad->toss(id,b);
    for(const auto& b:sameFoes.minds.packets(now)) for(const auto id:all) (void)steamSquad->toss(id,b);
    for(const auto& b:sameFoes.flights.packets(SameFoes::flightClock())) for(const auto id:all) (void)steamSquad->toss(id,b);
    recordFoes(say && !all.empty());
    if(!say || all.empty()) return;
    const auto d=sameFoes.minds.counts();
    LOGI("Co-op same minds: writes=%d foes=%u other than the leader's=%u with a running AI=%u written=%u refused=%u",SameFoes::writesMinds(),d.foes,d.other,d.runs,d.written,d.refused);
    if(SameFoes::anyFlight()){const auto l=sameFoes.flights.counts();LOGI("Co-op enemies: known=%u flown by the leader=%u given back=%u furthest=%.1f ms=%.3f most=%.3f cannot be read=%u shields up=%u",l.foes,l.flown,l.odd,l.apart,l.ms,l.most,l.blind,l.shields);}
    const auto c=sameFoes.link.counts();
    LOGI("Co-op same enemies: foes=%u own hits=%u given back=%u taken off=%u destroyed=%u moved=%u put=%u refused=%u repaired=%u hits seen=%d strain: changed=%u staggered with a friend=%u guarded=%u for %llu ms | not out=%u told from here=%u following=%u",
         c.foes,c.hits,c.given,c.taken,c.destroyed,c.moved,c.put,c.refused,c.repaired,counts,c.strained,c.staggered,c.guarded,SameFoes::guardNow(mission),c.waiting,c.tells,c.follows);
}
// AC6VR_COOP_STUN=1: the AC of a friend whose strain gauge is full at the friend's is thrown here, too, by the game's own
// reaction. Off until a game has shown that it plays and ends as on the friend's PC (build/tmp/ws-coop/friend/REST.md).
void staggersFriends(ac6::cooppartner::Squadron& acs){
    const bool on=optionSet(L"AC6VR_COOP_STUN") && ac6::coopfoes::installReactions();
    if(on) acs.staggers([](const ac6::mem::Memory&,uintptr_t chr,uint64_t handle,float x,float z){
        const std::scoped_lock turn(askingReactions);
        auto& r=ac6::coopfoes::reactions();
        r.forget(GetTickCount64());
        return r.ask(chr,handle,x,z);
    });
    LOGI("Co-op friend's stagger: on=%d",on);
}
// An AC of a friend that has missed a swap of its weapon bay makes it later, by the game's own function. AC6VR_COOP_BAY=0: it does not.
void swapsHands(ac6::cooppartner::Squadron& acs){
    const bool on=!optionClear(L"AC6VR_COOP_BAY");
    if(on) acs.swaps(&ac6::coopstores::BayFix::game);
    LOGI("Co-op weapon bay: on=%d known=%d",on,ac6::coopstores::bayKnown(ac6::mem::process()));
}
// The enemies of a squad (coop_foes_trial.hpp): of the Steam squad on every one of its PCs, by its size
// when the map is entered. AC6VR_COOP_FOES=2..4: of a squad of that size in a sortie of one, to check
// their number and durability on one PC. With a b behind the number (3b) every enemy waits for its copies as a boss
// does (coop_foes_boss.hpp). With an s (3s) none is added, but every enemy is stronger. Off without either.
// AC6VR_COOP_PARTNER=1: a second AC with the own parts that repeats the own requests
// (coop_partner_native.hpp), to check another pilot's AC on one PC. Off without it.
void trialSquad(const scene::Reading& seen,uint64_t now){
    static bool everyBoss=false,stronger=false;
    static const unsigned asked=[]{
        wchar_t option[3]{};
        const auto n=GetEnvironmentVariableW(L"AC6VR_COOP_FOES",option,3);
        everyBoss=n==2 && option[1]==L'b';
        stronger=n==2 && option[1]==L's';
        return (n==1 || everyBoss || stronger) && option[0]>=L'2' && option[0]<=L'4'?unsigned(option[0]-L'0'):0u;
    }();
    // 1: as for a pilot alone. An event is that for any number of them (coop_foes_boss.hpp, kEvents).
    const auto mission=missionWatch.now().mission;             // 0: not known yet, so nobody is made for it
    const unsigned pilots=asked || mission?ac6::coopfoes::Trial::pilotsIn(mission,asked?asked:steamSquad?steamSquad->difficulty():0u):0u;
    const bool onlyStronger=asked?stronger:steamSquad && steamSquad->onlyStronger();
    static bool foes=false;     // a map that was entered with friends is played to its end that way
    foes|=pilots!=0;
    static const bool partner=[]{
        wchar_t option[2]{};
        return GetEnvironmentVariableW(L"AC6VR_COOP_PARTNER",option,2)==1 && option[0]==L'1';
    }();
    if(!foes && !partner) return;
    const auto& m=ac6::mem::process();
    // The enemies and the AC are made in the update of the own AC, on the game's thread. Only a test run that has the
    // observer itself (AC6VR_COOP_DOWN) leaves it to this one.
    using Mirror=ac6::cooppartner::Mirror;
    static struct {
        std::mutex guard;
        bool playing{};
        uint64_t map=1;
        unsigned pilots{};
        bool onlyStronger{},alone{};                           // alone: nobody of the squad is left
        ac6::coopfoes::Trial::Status foes;
        Mirror::State second{Mirror::State::Waiting};
        uintptr_t partner{};
    } shared;
    static ac6::coopfoes::Trial trial;
    static Mirror mirror(ac6::cooppartner::Puppet::gameReset(m));
    static const auto work=+[]{
        const auto& memory=ac6::mem::process();
        const auto ms=GetTickCount64();
        bool play=false,alone=false;
        uint64_t where=0;
        {
            const std::scoped_lock hold(shared.guard);
            play=shared.playing;
            where=shared.map;
            alone=shared.alone;
            trial.squad(shared.pilots,shared.onlyStronger);
            trial.everyBoss(everyBoss);
        }
        trial.standing(alone?1u:ac6::coopfighters::now());             // what the enemies' hits do goes by who can fight right now
        (void)trial.step(memory,ms,play,where);
        // A boss there is only one of hits harder, too, or every enemy: each PC does that for its own pilot (coop_foes_hit.hpp).
        if(auto a=trial.attack();a.everybody || !a.bosses.empty() || a.added>1.f || ac6::coopfoes::hitStrength().wanted()){
            (void)ac6::coopfoes::installHits();
            ac6::coopfoes::hitStrength().set(a.factor,std::move(a.bosses),a.everybody,a.added);
        }
        sameFoes.update(memory,trial,ms);
        // The hits of this frame are counted. A boss that is down goes on for its copy, and every boss has its gauge.
        const auto target=ac6::mem::lockTarget(memory,ac6::mem::localPlayer(memory)).value_or(ac6::mem::kNoHandle);
        if(const auto h=trial.after(memory,ms,target)) sameFoes.link.change(memory,h->original,h->copy);
        // AC6VR_COOP_LEAD_ECHO=1, with AC6VR_COOP_FOES=2: the second one of an enemy flies after the first (coop_foes_lead.hpp).
        // =2: the mission's own one flies after the second.
        static const unsigned echoes=[]{wchar_t option[2]{};return GetEnvironmentVariableW(L"AC6VR_COOP_LEAD_ECHO",option,2)==1 && (option[0]==L'1' || option[0]==L'2')?unsigned(option[0]-L'0'):0u;}();
        if(echoes){
            static ac6::coopfoes::LeadEcho echo{&SameFoes::flightClock,nullptr,echoes==2};
            const std::array<ac6::coopfoes::LeadLink::Pilot,1> me{{{1,ac6::mem::localPlayer(memory)}}};
            echo.update(memory,{1,play?uint32_t(where):0u,false,trial.copies(),me,{}},SameFoes::flightClock());
            static uint64_t said=0;
            if(ms-said>=2000){said=ms;const auto e=echo.counts();LOGI("Co-op enemy echo: known=%u flown=%u given back=%u furthest=%.1f ms=%.3f most=%.3f cannot be read=%u shields up=%u of %u",e.foes,e.flown,e.odd,e.apart,e.ms,e.most,e.blind,e.shields,echo.led().shields);}
        }
        const auto foes=trial.state();
        const auto second=partner?mirror.step(memory,ms,play,where):Mirror::State::Waiting;
        const std::scoped_lock hold(shared.guard);
        shared.foes=foes;
        shared.second=second;
        shared.partner=mirror.partner();
    };
    static const bool attached=[]{
        if(!ac6::attachCoopAir()) return false;
        ac6::coopGameWork[1]=work;
        return true;
    }();
    static ac6::coopfoes::Trial::Status last;
    static uint64_t map=1,gone=0;                              // gone: since when the own AC is not there
    static bool another=false;
    if(seen.known && !seen.loading) gone=0,another=false;
    else if(seen.known && !another){                           // a frame or two without it are no other map
        if(!gone) gone=now;
        if(now-gone>=100) ++map,another=true;
    }
    // Behind the pause menu of a squad the world goes on (coop_air.hpp), and so do its enemies. worldRuns() is of the picture
    // before: the first one of a menu still counts, or every menu would cost the 3 s after which Trial begins.
    static bool menuBefore=false;
    const bool menuNew=seen.paused && !menuBefore;
    menuBefore=seen.known && seen.paused;
    const bool playing=seen.known && seen.control && !seen.loading && !seen.scene && !seen.cut && (!seen.paused || menuNew || ac6::coopAir().worldRuns());
    {
        const std::scoped_lock hold(shared.guard);
        shared.playing=playing;
        shared.map=map;
        shared.pilots=pilots;
        shared.onlyStronger=onlyStronger;
        shared.alone=!asked && steamSquad && steamSquad->others().empty();
    }
    if(!attached) work();
    const std::scoped_lock hold(shared.guard);
    const auto status=shared.foes;
    if(status!=last){
        last=status;
        LOGI("Co-op enemies as for %u pilots: originals=%u copies=%u%s bosses waiting=%u second forms=%u gone on for a copy=%u gauges=%u made stronger=%u once more=%u places from the table=%u no room=%u",pilots,
             status.originals,status.replicas,status.stopped?" stopped":"",status.waiting,status.secondForms,status.takenOver,status.gauges,status.stronger,status.again,status.known,status.crowded);
    }
    if(!partner) return;
    static auto was=Mirror::State::Waiting;
    static uint64_t counted=0;
    const auto state=shared.second;
    ac6::coopdown::trial().ally=shared.partner;
    if(state!=was || (state==Mirror::State::Mirroring && now-counted>5000)){
        static const char* names[]{"waiting","creating","settling","mirroring","stopped"};
        was=state;
        counted=now;
        LOGI("Co-op partner: %s updates=%llu",names[int(state)],mirror.updates());
    }
}
// A sortie with friends: their ACs (coop_squadron.hpp), the own shutdown and restart, the voice, and the pause menu
// that does not stop the world (coop_air.hpp). They are the pilots of the lobby who went out on the same sortie
// (AC6VR_COOP_ROW=1 and AC6VR_COOP_STEAM=1). Off without it.
// AC6VR_COOP_PARTNER=2  one PC: a pilot who does what the own one did 0.08 s ago
// AC6VR_COOP_PARTNER=3  the same; the own AC is shot down after 4 s of play and the starter is pressed at READY
// AC6VR_COOP_SHOT=20    with 3: shot down after so many seconds (2 to 60, else 4)
// AC6VR_COOP_PRESS=6    with 3: the starter so many seconds after READY (2 to 60, else 2), to see the emergency camera
// AC6VR_COOP_VOICE=1    with these two: the own voice comes back from that pilot, once COM is on. Without it nothing
//                       touches the microphone or the speakers.
struct CoopNow {uint64_t self{},room{};int mission{};std::vector<uint64_t> others;} coopNow;
// How far the mission is, here and on the friends' PCs (coop_mission_news.hpp), once per presented frame. The log tells
// of their boss fights, and how it ended for them.
// Won by one is won by all: five seconds after a friend the own game ends the mission as won, too. AC6VR_COOP_FINISH=0: it does not.
// `echo`: the pilot of AC6VR_COOP_PARTNER wins after 20 s of the mission.
// A guest whose host is gone (coop_home.hpp): waits, tells the pilot, and goes back to the garage by the game's own "give
// up". `h`: what is known of the host. `free`: the world runs, without a film.
ac6::coophome::Watch& hostWatch(){static ac6::coophome::Watch w;return w;}
void followHost(bool guest,ac6::coophome::Host h,bool free,uint64_t now){
    namespace ch=ac6::coophome;
    const auto& m=ac6::mem::process();
    const auto& s=missionWatch.now();
    auto& watch=hostWatch();
    static ch::Errand errand;
    static const auto giveUp=ch::Way::game(m);
    static const bool can=giveUp && ac6::attachCoopAir() && (ac6::coopGameWork[2]=+[]{errand.work(ac6::mem::process(),true,[]{giveUp();});},true);
    if(const auto reply=errand.reply();reply!=ch::Errand::Reply::none){
        const bool taken=reply==ch::Errand::Reply::taken;
        watch.went(reply!=ch::Errand::Reply::refused,now);
        if(reply!=ch::Errand::Reply::refused) LOGI("Co-op home: asked for the garage, taken=%d mission=%d out of the lobby=%d",taken,s.mission,watch.parts());
        if(taken && watch.parts() && steamSquad) steamSquad->part();
        static auto last=ch::Way::Bar::none;                    // each reason once in a row
        const auto why=reply==ch::Errand::Reply::refused?errand.why():ch::Way::Bar::none;
        if(why!=last && why!=ch::Way::Bar::none) LOGI("Co-op home: not asked for the garage: %s (mission=%d)",ch::Way::name(why),s.mission);
        last=why;
    }
    h.way=can;
    // With the whole squad down nobody here has anything left to read or to wait for: at once.
    [](auto& host){if constexpr(requires{host.fell;}) host.fell=ac6::coopAir().fell();}(h);
    h.stays=steamSquad && steamSquad->homeless();
    watch.step(s,guest,h,now);
    if(watch.due() && free) errand.want(s.mission,s.script); else errand.drop();
    static bool stood=false;
    if(const bool stands=watch.due() && !free;stands!=stood){stood=stands;LOGI("Co-op home: due, and the world stands still=%d",stands);}
    const auto& v=watch.view();
    auto line=ch::text(v,ac6::coopnative::japanese(m));
    auto number=v.number;
    if(line.empty() && ac6::coopscript::scriptHelp().waitsForFriends(GetTickCount64())){
        line=ac6::coopscript::waiting(ac6::coopnative::japanese(m));
        number=ac6::coopscript::kWaiting;
    }
    // Alone in the first mission and READY: the count until it begins again for all (coop_first.hpp).
    if(line.empty() && lobbyRows)
        if(const auto& l=lobbyRows->desk().view();l.in() && l.phase==ac6::lobby::Phase::Count && ac6::lobby::early(l.lines[l.self].place)){
            line=ac6::coopnative::statusText(l,ac6::coopnative::japanese(m));
            number=ac6::coopscript::kWaiting+1;
        }
    ac6::coopnotice::board().set({line,number});             // the front monitor of the cabin
    if(display && !line.empty()) display->notice(line);        // the HUD of the game's own view
    static auto was=ch::Watch::View{};
    static bool held=false;
    if(v.phase!=was.phase || v.soon!=was.soon || v.busy!=was.busy || v.hand!=was.hand || held!=watch.holds()){
        static const char* names[]{"none","no word of it","it is somewhere else","it is back"};
        LOGI("Co-op home: host %s, quiet=%llu ms on the line=%d in the lobby=%d, garage in %d s soon=%d by hand=%d held=%d (can=%d)",names[int(v.phase)],h.quiet,h.reached,h.lobby,v.seconds,v.soon,v.hand,watch.holds(),can);
        was=v;held=watch.holds();
    }
}
// `free`: see followHost().
// What a script asks of the own pilot alone, and the last chance of a fight, for all of the squad (coop_script_help.hpp).
void shareScript(const ac6::coopnews::Facts& here){
    auto& help=ac6::coopscript::scriptHelp();
    static const bool listens=(steamSquad->shared.push_back([](uint64_t id,std::span<const uint8_t> b){
        (void)ac6::coopscript::scriptHelp().hear(id,b,GetTickCount64());
    }),true);
    (void)listens;
    const auto now=GetTickCount64();
    const auto all=steamSquad->others();
    help.keep(all);
    if(!all.empty()){
        static const bool on=ac6::coopscript::install();
        static const bool told=(LOGI("Co-op script help: on=%d",on),true);
        (void)told;
    }
    // Nothing of the old world is told while the next one loads: a slow PC would tell the others of the try before.
    help.step(here.mission,missionWatch.now().loaded?here.load:0,now,ac6::coopscript::Over{ac6::mem::process()});
    if(const auto p=help.packet(now)) for(const auto id:all) (void)steamSquad->toss(id,*p);
    static ac6::coopscript::ScriptHelp::Count was;
    static uint64_t told=0;
    if(const auto c=help.counts();c!=was && now-told>2000){
        was=c;
        told=now;
        LOGI("Co-op script help: by a friend's hit=%u by a friend's event=%u last chance over=%u ended=%u too late for a stage=%u",c.helpedByHit,c.helpedByDone,c.held,c.released,c.tooLate);
    }
}
// What the friends' news say of them, for flySquad(): Squadron::news().
struct FriendNews{uint64_t id;std::optional<uint64_t> aloft;bool home;std::optional<ac6::coopnews::Facts> facts;};
std::vector<FriendNews> friendNews;
void shareMission(bool echo,bool free,uint64_t now){
    namespace cn=ac6::coopnews;
    static const bool forAll=[]{
        const bool on=!optionClear(L"AC6VR_COOP_FINISH");
        LOGI("Co-op mission: won by one is won by all=%d",on);
        return on;
    }();
    static cn::MissionNews news;
    static cn::MissionFinish finish;
    static ac6::coopstory::Story story;                        // the turns of the story, and what the save keeps
    const auto& m=ac6::mem::process();
    for(const auto& e:missionWatch.update(m)) if(e.kind!=ac6::progress::Kind::step)
        LOGI("Co-op mission: %s number=%d mission=%d load=%u",ac6::progress::name(e.kind),e.number,e.mission,missionWatch.now().load);
    const auto here=cn::Facts::of(missionWatch.now());
    news.step(here,now);
    const auto bytes=news.packet();
    if(echo){
        static cn::MissionNews other;
        static uint64_t ran=0,before=now;
        ran=here.running?ran+std::min<uint64_t>(now-before,100):0;
        before=now;
        auto there=here;
        // AC6VR_COOP_FINISH=1, said and not only left out: that pilot wins after 20 s of the mission
        static const bool wins=optionSet(L"AC6VR_COOP_FINISH");
        if(wins && ran>20000) there.outcome=ac6::progress::Outcome::succeeded;
        other.step(there,now);
        if(const auto p=other.packet()) (void)news.hear(ac6::cooppartner::Echo::kPilot,*p);
    }else{
        static const bool listens=(steamSquad->shared.push_back([](uint64_t id,std::span<const uint8_t> b){(void)news.hear(id,b);}),true);
        (void)listens;
        const auto all=steamSquad->others();
        news.keep(all);
        friendNews.clear();
        for(const auto id:all) friendNews.push_back({id,news.aloft(id),news.home(id),news.of(id)});
        if(bytes) for(const auto id:all) (void)steamSquad->toss(id,*bytes);
        const auto behind=news.answers();
        for(const auto& [id,past]:behind) (void)steamSquad->toss(id,past);   // also from the garage
        if(!behind.empty()) if(const auto turn=story.late()) for(const auto& [id,past]:behind) (void)steamSquad->toss(id,*turn);
        shareScript(here);
    }
    if(!echo){
        static const bool follows=(steamSquad->shared.push_back([](uint64_t id,std::span<const uint8_t> b){if(id==steamSquad->leader()) (void)story.hear(b);}),true);
        (void)follows;
        const auto lead=steamSquad->leader();
        static ac6::coopstory::HostLine hostLine;
        story.step(m,missionWatch.now(),steamSquad->crew()>0,lead && lead==steamSquad->self(),now,news.ended(),hostLine.cut(lead,steamSquad->hostQuiet(),lead && steamSquad->reaches(lead),news));
        if(const auto turn=story.packet()) for(const auto id:steamSquad->others()) (void)steamSquad->toss(id,*turn);
        const std::array<int,3> is{here.running && steamSquad->crew()?1+int(story.record(m)):0,int(story.answered),int(story.waiting())};
        static std::array<int,3> was{};
        if(is!=was){
            static const char* names[]{"no sortie","the next mission","a replay","not kept: the story went another way than on the host's PC","not readable"};
            was=is;
            LOGI("Co-op story: %s, answers of the host=%d waiting for one=%d",names[is[0]],is[1],is[2]);
        }
        const auto host=lead?news.of(lead):std::nullopt;
        const bool cut=steamSquad->cut();                          // the host whose own line broke goes home like everybody else (224)
        static bool wasCut=false;
        if(cut!=wasCut){wasCut=cut;if(cut) LOGI("Co-op home: this PC was the host, and its own line is cut: disbanded");}
        followHost(steamSquad->crew()>0 && (cut || !story.leads()) && !steamSquad->elsewhere(),{lead!=0,steamSquad->hostQuiet(),lead && steamSquad->reaches(lead),host && steamSquad->hostOut() && ac6::coophome::along(host->mission,here.mission),news.ended() && story.settled()},free,now);
    }else{
        // AC6VR_COOP_HOME=<s>: the pretended host says nothing any more after so many seconds of the mission
        static const uint64_t after=[]{wchar_t option[8]{};return GetEnvironmentVariableW(L"AC6VR_COOP_HOME",option,8)?uint64_t(std::max(1,_wtoi(option)))*1000:0;}();
        static uint64_t flown=0,last=now;
        if(after && free && here.running) flown+=std::min<uint64_t>(now-last,100);
        last=now;
        if(after) followHost(true,{true,flown>after?flown-after:0,false,true,false},free,now);
    }
    for(const auto& w:news.said()) LOGI("Co-op mission: a friend says %s number=%d",cn::name(w.what),w.number);
    static auto was=cn::MissionFinish::State::idle;
    static bool could=false;
    const bool won=news.won();
    if(won!=could){could=won;LOGI("Co-op mission: won by a friend and not here=%d",won);}
    const auto state=finish.step(m,missionWatch.now(),forAll && won,now,[&]{return echo || story.settle(m);});
    if(state!=was){
        static const char* names[]{"idle","asked","ended","refused","waits for the host's turn of the story"};
        was=state;
        LOGI("Co-op mission: end for all %s",names[int(state)]);
    }
}
// The voice of a lobby (voice_lobby.hpp), once per presented frame, whatever is on the screen: garage, load, mission, film.
// What the lobby says comes from lobbyVoice(), which it writes in every frame.
// A driven run (AC TEST by a script) or one with the squad that is not there (AC6VR_COOP_MOCK) never opens the microphone or the
// headphones: a made-up voice goes round in this PC. AC6VR_COOP_VOICE=1 takes the real ones all the same.
// `ended`: the page of the mission's end is up, RESULT or the menu of a failure.
void speakInLobby(bool ended){
    // The two MUTE, in the lobby and in the cabin, are one switch, with and without a lobby.
    static ac6::TwoHandled deaf(ac6::lobbyMute());
    bool listed=ac6::lobbyMute();
    const bool mute=deaf.step(listed,display?std::optional(display->radio().mute):std::nullopt);
    if(listed!=mute) ac6::lobbyMute().compare_exchange_strong(listed,mute);
    if(display) display->radio().mute=mute;

    auto [v,at]=ac6::lobbyVoice().dated();
    if(ac6::ownVoice().step(v,display?std::optional(display->radio().enabled):std::nullopt)) LOGI("Lobby voice: the own row is kept");
    using Place=ac6::LobbyVoice::Place;
    // A shutdown is over in the garage, and with the mission.
    const bool home=v.room?v.place!=Place::Mission:sceneNow.known && !sceneNow.loading && sceneNow.mission.value_or(0)==ac6::start::garage;
    // Shot down: by the squad, which holds the game's own end off, or no AP is left. Read here and not from what the eyes were
    // shown: with the headset off nobody is shown anything, and the friends hear the AC go all the same.
    static bool bare=false;
    bare=sceneNow.known && !sceneNow.loading && (sceneNow.control || bare) && sceneNow.ap && *sceneNow.ap<=0;
    const auto own=ac6::coopAir().own();
    const uint64_t fell=own.down?own.shutdown+1:bare?1:0;
    ac6::LobbyCabin cabin{!v.sendMuted,mute};
    if(display) cabin=display->lobbyCabin(home || ended || (sceneNow.known && sceneNow.loading),fell);
    // A squad without the list of a lobby: the one that is not there (cp::Echo, room 1), or AC6VR_COOP_ROW=0.
    const bool listless=!v.room && coopNow.room && !coopNow.others.empty(),echo=listless && coopNow.room==1;
    if(listless){
        v.self=coopNow.self;
        v.room=coopNow.room;
        v.place=Place::Mission;
        v.mission=coopNow.mission;
        for(const auto id:coopNow.others) if(v.count<v.others.size()) v.others[v.count++].id=id;
        at=std::chrono::steady_clock::now();
    }
    if(!lobbyRadio){
        if(!v.room) return;
        if((voiceAlone() || echo) && ac6::VoiceLoop::mode.load()==ac6::VoiceLoop::Mode::Off)
            ac6::VoiceLoop::mode=optionSet(L"AC6VR_COOP_VOICE")?ac6::VoiceLoop::Mode::Echo:ac6::VoiceLoop::Mode::Quiet;
        LOGI("Lobby voice: %s",ac6::VoiceLoop::mode.load()==ac6::VoiceLoop::Mode::Off?"over Steam":"on this PC only");
        lobbyRadio=new ac6::LobbyRadio;
    }
    // The tones of COM are as loud as the game's own speech is set to be. The voices of the friends are not: they are as loud as in a call (voice_loudness.hpp).
    static const auto mixer=ac6::boot::Engine::of(GetModuleHandleW(nullptr));
    static float set=-1;
    static unsigned beat=0;
    if(beat++%32==0) if(const float level=ac6::voiceloud::ask(mixer);level!=set){
        set=level;
        ac6::voiceloud::gameLevel=level;
        LOGI("Lobby voice: %.3f of full scale by the game's volume settings, for the tones of COM alone. The voices at most %.2f",level,ac6::voiceloud::kMost);
    }
    if(const auto heard=ac6::voiceloud::played.tell(GetTickCount64())) LOGI("Lobby voice: played for %.1f s, up to %.4f of full scale",heard->seconds,heard->most);
    // Where a voice is lost (voice_tally.hpp). The four letters are those of "Co-op link:".
    if(const auto f=ac6::voiceTally().fault(GetTickCount64())) LOGI("Lobby voice: trouble: %s, code=%d times=%u",ac6::VoiceTally::name(f->what),f->code,f->times);
    if(const auto n=ac6::voiceTally().tell(GetTickCount64())){
        LOGI("Lobby voice: own: microphone=%u none=%u raw=%.4f volume=%.1f goes out=%.4f | here: VOL=%.2f mute=%d master=%.2f game=%.3f plays=%.4f no room=%u | ticks=%u slow=%u longest=%.0f ms ahead=%u | speech=%.4f lifted=%.2f | echo left out=%u way=%u ms x%.3f | taken off: %s, in %u blocks by %.0f dB",
             n->mic,n->none,n->raw,v.send,n->out,n->volume,n->mute,n->lever,n->game,n->all,n->full,n->ticks,n->slow,n->longest,n->ahead,n->level,n->lift,n->back,n->delay,n->path,
             n->source==2?"all that the PC plays":n->source?"the voices alone":"nothing",n->echoes,n->cleaned());
        for(const auto& f:n->friends) if(f.id)
            LOGI("Lobby voice: %04X: sent=%u refused=%u result=%d radio off=%u | came=%u other=%u played=%u gaps=%u late=%u raw=%.4f volume=%.1f heard=%.4f | speech=%.4f lifted=%.2f",
                 recordTag(f.id),f.sent,f.refused,f.result,f.off,f.came,f.other,f.played,f.gaps,f.late,f.raw,f.gain,f.heard,f.level,f.lift);
    }
    const auto ear=lobbyRadio->step(v,at,cabin);
    ac6::lobbyEar().put(ear);
    if(display) display->microphone(v.room && v.place==Place::Garage?
        ac6::voicemark::Face::of(ear,ac6::coopnative::japanese(ac6::mem::process()),cabin.mute || !(cabin.volume>0)):ac6::voicemark::Face{});
    static int shown=-1;
    const int state=int(ear.mic)|int(ear.listens)<<3|int(v.place)<<4|int(v.count)<<6|int(v.sendMuted)<<8|int(cabin.on)<<9|int(cabin.mute)<<10|int(lobbyRadio->fall())<<11;
    if(state==shown) return;
    shown=state;
    static const char* mics[]{"closed","muted","missing","soon","open"};
    static const char* places[]{"garage","AC TEST","mission"};
    static const char* falls[]{"no","breaks up","cut","faint"};       // a shutdown, on both voices
    LOGI("Lobby voice: %s others=%u microphone=%s listens=%d muted=%d tick=%llu com=%d mute=%d down=%s",v.room?places[int(v.place)]:"no lobby",
         v.count,mics[int(ear.mic)],ear.listens,v.sendMuted,GetTickCount64(),cabin.on,cabin.mute,falls[int(lobbyRadio->fall())]);
}
// The switch that opens the lock on allies (ally_lock.hpp), once per presented frame, with or without a squad: it goes
// back by itself at every load, outside a sortie, when the own AC is down and in the view without a cabin.
// AC6VR_COOP_ALLYLOCK=<s>,<s>,...  test runs only: the button is pushed that many seconds of play into the sortie
void keepAllyLock(const scene::Reading& seen,uint64_t now){
    static ac6::allylock::Keeper keeper;
    static const std::vector<uint64_t> pushes=[]{
        wchar_t option[64]{};
        std::vector<uint64_t> all;
        if(const auto n=GetEnvironmentVariableW(L"AC6VR_COOP_ALLYLOCK",option,64);n && n<64)
            for(const wchar_t* at=option;*at && all.size()<8;){
                wchar_t* end=nullptr;
                const double s=wcstod(at,&end);
                if(end==at || s<=0 || s>600) break;
                all.push_back(uint64_t(s*1000));
                at=*end==L','?end+1:end;
            }
        if(!all.empty()) LOGI("Ally lock: the button is pushed by itself, %zu times",all.size());
        return all;
    }();
    static uint64_t load=1,played=0,before=now;
    static size_t pushed=0;
    static bool wasLoading=false;
    static int mission=0;
    if(seen.known){
        if(seen.loading && !wasLoading) ++load;
        wasLoading=seen.loading;
        if(!seen.loading) mission=seen.mission.value_or(0);
    }
    const bool sortie=seen.known && !seen.loading && mission>0 && mission!=ac6::start::garage;
    auto& board=ac6::allylock::board();
    const auto was=board.view();
    if(keeper.step(board,{load,sortie,ac6::viewmode::cockpit(),ac6::coopAir().own().down || (seen.ap && *seen.ap<=0)})) played=0,pushed=0;
    if(sortie && seen.control && !seen.paused && (!acTestOperation || operationRecord.running(now))) played+=std::min<uint64_t>(now-before,100);
    before=now;
    if(pushed<pushes.size() && played>=pushes[pushed]){++pushed;(void)board.press();}
    static uint32_t turn=0;
    static bool ally=false;
    const auto v=board.view();
    if(v.turn==turn && v.ally==ally) return;
    if(was.on && !v.on && v.turn!=was.turn) LOGI("Ally lock: back to off");
    turn=v.turn;
    ally=v.ally;
    LOGI("Ally lock: on=%d an ally is locked=%d turn=%u tick=%llu",v.on,v.ally,v.turn,now);
}
// What the friends have switched, for the alert in the cabin. `name(id)` is asked for only when there is something to say.
template<class Name> void hearAllyLocks(ac6::cooppartner::Squadron& acs,std::span<const uint64_t> pilots,uint64_t load,uint64_t now,Name name){
    static ac6::allylock::News news;
    static uint64_t was=0;
    static std::vector<uint64_t> there;
    if(load!=was){was=load;news.clear();there.clear();}
    for(const auto id:there) if(std::find(pilots.begin(),pilots.end(),id)==pilots.end()) news.left(id);
    there.assign(pilots.begin(),pilots.end());
    for(const auto id:there) if(const auto word=acs.ally(id);word && news.hear(id,*word,now)){
        ac6::allylock::board().warn(name(id));
        LOGI("Ally lock: a friend has switched it on tick=%llu",now);
    }
}
// The name and the AP above each friend's AC. The markers draw them (friend_tags.hpp).
template<class Name> void shareTags(ac6::cooppartner::Squadron& acs,bool shows,Name name){
    ac6::friendtags::Tags tags{};
    if(shows){
        const auto all=acs.signs();
        for(size_t i=0;i<tags.size() && i<all.size();++i) if(const auto& s=all[i];s.id)
            tags[i]={s.chr,s.handle,name(s.id),s.ap,s.full,s.down,s.silent,s.reboot,true,s.at};
    }
    ac6::friendtags::board().put(std::move(tags));
}
// How many pilots can fight right now, for the strength of the enemies' attacks (coop_fighters.hpp): the same number on
// every PC. `plays`: the controls are in hand. `mission`: 0 in the garage.
void shareFighters(bool echo,bool plays,int mission,uint64_t load,uint64_t now){
    namespace cf=ac6::coopfighters;
    static cf::Fighters all;
    const bool down=ac6::coopAir().own().down;
    std::vector<uint64_t> others;
    unsigned crew=mission?2:0,madeFor=crew;
    bool host=true;
    if(echo){                                                  // the pretended pilot is never shot down
        static cf::Fighters other;
        const std::array<uint64_t,1> me{ac6::cooppartner::Echo::kSelf};
        others={ac6::cooppartner::Echo::kPilot};
        other.step({mission,load,plays,false,false},me,now);
        if(const auto b=other.packet()) (void)all.hear(others[0],false,*b);
    }else{
        static const bool listens=(steamSquad->shared.push_back([](uint64_t id,std::span<const uint8_t> b){(void)all.hear(id,id==steamSquad->leader(),b);}),true);
        (void)listens;
        others=steamSquad->others();
        crew=steamSquad->crew();
        madeFor=steamSquad->difficulty();
        host=steamSquad->leader()==steamSquad->self();
    }
    all.step({mission,load,plays,down,host},others,now);
    if(const auto b=all.packet();b && !echo) for(const auto id:others) (void)steamSquad->toss(id,*b);
    cf::ableBoard().store(cf::shown(crew,cf::kMost,all.total()),std::memory_order_release);
    const auto n=cf::shown(crew,madeFor,all.total());
    if(n==cf::now()) return;
    cf::board().store(n,std::memory_order_release);
    LOGI("Co-op fighters: %u of %u can fight, made for %u, down here=%d",n,crew,madeFor,down);
}
// The squad goes on together through a mission: scenes, checkpoints, restarts (coop_catch_up.hpp).
// AC6VR_COOP_CATCHUP=0  every PC for itself
//                   =1  with AC6VR_COOP_PARTNER: the pilot who is not there is always 8 s ahead, for a check on one PC
//                   =2  the same, and the own AC is set down 30 m further three times (AC TEST)
ac6::catchup::Live* catchUp=nullptr;
// AC6VR_COOP_OBEYS=<s>, with AC6VR_COOP_PARTNER and AC6VR_COOP_CATCHUP=1: that pilot is the host. Once both are down he begins the mission
// again so many seconds later, and this PC has to follow. In ms, 0: no such test.
uint64_t testHost(){
    static const uint64_t after=[]{wchar_t option[4]{};const auto n=GetEnvironmentVariableW(L"AC6VR_COOP_OBEYS",option,4);return n>0 && n<4?uint64_t(std::clamp(_wtoi(option),1,99))*1000:0;}();
    return after;
}
void shareCatchUp(const scene::Reading& seen,bool echo,uint64_t now){
    namespace cu=ac6::catchup;
    static const wchar_t option=[]{wchar_t t[2]{};return GetEnvironmentVariableW(L"AC6VR_COOP_CATCHUP",t,2)==1?t[0]:L' ';}();
    if(option==L'0' || (echo && option!=L'1' && option!=L'2')) return;
    static cu::Live live(ac6::mem::process(),std::filesystem::path(folder)/L"catch-up.txt");
    if(!catchUp){
        if(echo) live.alone();
        if(echo && option==L'2') live.hops();
        LOGI("Co-op catch up: works=%d echo=%d%s%s",live.works(),echo,live.works()?"":" off: ",live.why().c_str());
        catchUp=&live;
        if(!echo && lobbyRows) lobbyRows->desk().behind(!live.works());
    }
    if(!echo){
        static const bool listens=(steamSquad->shared.push_back([](uint64_t id,std::span<const uint8_t> b){(void)live.part.hear(id,b);}),true);
        (void)listens;
        live.part.keep(steamSquad->others());
    }
    const bool still=!seen.known || !seen.control || seen.scene || seen.cut || seen.loading || seen.film;
    if(echo && testHost()){
        static uint64_t since=0;
        static bool chosen=false;
        if(!ac6::coopAir().obeys()) since=0;
        else if(!since){since=now;chosen=false;}
        else if(!chosen && now-since>=testHost()){chosen=true;live.echo->chooses=true;LOGI("Co-op echo: the host begins the mission again");}
    }
    const auto bytes=live.step(missionWatch,echo?1:steamSquad->self(),still,now,!echo && steamSquad->leader()==steamSquad->self());
    if(bytes && !echo) for(const auto id:steamSquad->others()) (void)steamSquad->toss(id,*bytes);
    const auto did=live.report();
    if(did.marks) LOGI("Co-op catch up: conditions met by a friend=%d",did.marks);
    if(did.moved) LOGI("Co-op catch up: set down beside pilot %04X at %.1f %.1f %.1f map known=%d",recordTag(did.moved->to),double(did.moved->at.x),double(did.moved->at.y),double(did.moved->at.z),!did.moved->blind);
    if(did.inside) LOGI("Co-op catch up: inside already");
    static uint64_t quiet=0;
    if(did.none && now>=quiet){quiet=now+5000;LOGI("Co-op catch up: no safe place among %zu yet",did.spots);}
    if(const auto f=live.felt()) LOGI("Co-op catch up: here %.2f %.2f %.2f floor=%.2f steep=%d open=%d%d%d%d%d foe=%.0f took=%.0f us",double(f->at.x),double(f->at.y),double(f->at.z),
        f->floor?double(f->floor->y):-99999.,f->floor && f->floor->steep,f->open[0],f->open[1],f->open[2],f->open[3],f->open[4],double(f->foe),double(f->us));
    if(did.began!=cu::Again::no) LOGI("Co-op catch up: again %s with a friend",did.began==cu::Again::checkpoint?"from the checkpoint":"from the beginning");
    static bool was=false;
    static size_t had=0;
    if(const bool is=live.part.isBehind();is!=was){was=is;LOGI("Co-op catch up: behind=%d",is);}
    if(const auto n=live.part.doneHere();n!=had){had=n;LOGI("Co-op catch up: events done here=%zu mission=%d checkpoint=%d",n,missionWatch.now().mission,missionWatch.now().place);}
    static int32_t round=0;
    if(const auto is=live.round(missionWatch.now().load);is!=round){round=is;LOGI("Co-op catch up: round=%d mission=%d load=%u",is,missionWatch.now().mission,missionWatch.now().load);}
    static bool inScript=false;
    if(const bool is=live.inScript();is!=inScript){inScript=is;LOGI("Co-op catch up: in the script's update=%d",is);}
    static uint64_t next=0;
    if(echo && now>=next){next=now+10000;LOGI("Co-op catch up: script system looked at=%u changed under it=%u between=%u",live.echo->looked.load(),live.echo->moved.load(),live.echo->changed.load());}
}
// All of a squad would begin at one spot: all but the host are set down beside it, behind the loading picture (coop_start_aside.hpp).
// AC6VR_COOP_ASIDE=0        everybody where the game puts him
//                 =2..4     test runs on one PC: as the second to the fourth pilot of a squad
//                 =1        test runs: only what the places around the start are like, as a line of the log
ac6::coopaside::Starter starter;
bool startsAside=false;
uint32_t toldStart=0;                                  // the world whose start is in the log
std::atomic<unsigned long> cameraThread{},ownThread{};  // whose turn it is: with the camera, in the update of the own AC
void startBeside() noexcept {
    try{
        cameraThread=GetCurrentThreadId();
        const auto& m=ac6::mem::process();
        static const auto ray=ac6::catchup::Carrier::Calls::of(m).ray;
        if(!ac6::coopplace::moves(m)) starter.work(m,ray,GetTickCount64());   // places mean nothing until the game has moved its origin
    }catch(...){}
}
void shareStart(uint32_t load,int mission){
    namespace ca=ac6::coopaside;
    static const wchar_t option=[]{wchar_t t[2]{};return GetEnvironmentVariableW(L"AC6VR_COOP_ASIDE",t,2)==1?t[0]:L' ';}();
    static const bool on=[]{
        const bool fits=ac6::catchup::fits(ac6::mem::process());
        startsAside=fits && option!=L'0';
        if(startsAside) ac6::cameraWork=&startBeside;
        LOGI("Co-op start: beside each other=%d%s",startsAside,fits?"":" off: another version of the game");
        return startsAside;
    }();
    if(!on) return;
    ca::Plan p{load,mission};
    if(option==L'1') p.seat=3,p.crew=4,p.looks=true;
    else if(option>=L'2' && option<=L'4') p.seat=unsigned(option-L'1'),p.crew=4;
    else if(steamSquad && steamSquad->crew()>1) p.seat=steamSquad->order(),p.crew=steamSquad->crew();
    p.all=option>=L'1' && option<=L'4';
    starter.plan(p);
    if(const auto r=starter.report()) toldStart=load,LOGI("%s | one thread=%d",ca::text(*r).c_str(),cameraThread==ownThread);
}
// AC6VR_COOP_TOUR=1  test runs without a lobby, with AC6VR_COOP_ASIDE: from the garage to every mission that the save has done, one after
//                    the other, and home by the game's own "give up" as soon as the start is in the log. =<mission>,<mission>: only these
// AC6VR_COOP_STAY=<s> stands at each start for so long first, as one who waits for his friends does: is he shot at there? (BACKLOG 203)
void tourStarts(const scene::Reading& seen,uint64_t now){
    namespace ca=ac6::coopaside;
    namespace ch=ac6::coophome;
    static const std::wstring option=[]{std::wstring t(600,L'\0');t.resize(std::min<size_t>(GetEnvironmentVariableW(L"AC6VR_COOP_TOUR",t.data(),600),599));return t;}();
    if(option.empty() || option==L"0" || squadRuns) return;
    const auto& m=ac6::mem::process();
    static ch::Errand errand;
    static const auto giveUp=ch::Way::game(m);
    static ac6::coopsortie::Trip trip(ac6::coopsortie::gameStart(m));
    static const bool attached=giveUp && ac6::attachCoopAir() &&
        (ac6::coopGarageWork=+[]{trip.work(ac6::mem::process());},ac6::coopGameWork[0]=+[]{ownThread=GetCurrentThreadId();errand.work(ac6::mem::process(),true,[]{giveUp();});},true);
    static ca::Tour* tour=nullptr;
    static uint32_t load=1;
    static bool wasLoading=false;
    static int mission=0;
    if(seen.known){
        if(seen.loading && !wasLoading) ++load;
        wasLoading=seen.loading;
        if(!seen.loading) mission=seen.mission.value_or(0);
    }
    for(const auto& e:missionWatch.update(m)) (void)e;
    const bool garage=seen.known && !seen.loading && mission==ac6::start::garage;
    trip.watch(seen.known?std::optional(garage):std::nullopt,now);
    shareStart(load,garage?0:mission);
    if(!tour){
        if(!garage) return;
        std::vector<int> all;
        if(option==L"1"){
            if(const auto marks=ac6::coopsortie::Marks::read(m)) for(const auto& r:marks->rows) if(r.mission<9000 && ac6::start::isMission(r.mission) && r.bits&marks->kDone) all.push_back(r.mission);
        }else for(size_t i=0;i<option.size();i=std::min(option.find(L',',i),option.size()-1)+1) if(const int n=_wtoi(option.c_str()+i);ac6::start::isMission(n)) all.push_back(n);
        LOGI("Co-op tour: missions=%zu works=%d",all.size(),attached);
        tour=new ca::Tour(attached?std::move(all):std::vector<int>{});
    }
    (void)errand.reply();
    const bool here=!garage && seen.known && !seen.loading && !seen.scene && !seen.cut && !seen.film && seen.control && seen.placed;
    static const uint64_t stay=[]{wchar_t o[8]{};return GetEnvironmentVariableW(L"AC6VR_COOP_STAY",o,8)?uint64_t(std::clamp(_wtoi(o),0,120))*1000:0;}();
    static uint64_t stoodFrom=0;
    static int full=0,least=0;
    static bool counted=false;
    if(!here) stoodFrom=0,counted=false;
    else if(!stoodFrom) stoodFrom=now,full=least=seen.ap.value_or(0);
    const auto stood=stoodFrom?now-stoodFrom:0;
    if(const int ap=seen.ap.value_or(least);stay && stoodFrom && !counted && ap<least){
        if(least==full) LOGI("Co-op tour: mission=%d first hit after=%llu ms ap=%d of %d",mission,stood,ap,full);
        least=ap;
    }
    const bool plays=here && stood>=stay;
    if(stay && plays && !counted){counted=true;LOGI("Co-op tour: mission=%d stood=%llu ms ap=%d of %d",mission,stood,least,full);}
    switch(tour->step(garage,plays,toldStart==load,now)){
    case ca::Tour::Do::go: LOGI("Co-op tour: mission=%d asked=%d",tour->mission(),trip.ask(tour->mission()));break;
    case ca::Tour::Do::home: errand.want(missionWatch.now().mission,missionWatch.now().script);LOGI("Co-op tour: home from %d",mission);break;
    case ca::Tour::Do::over: LOGI("Co-op tour: over");break;
    case ca::Tour::Do::nothing: break;
    }
}
// All begin a mission together: who has loaded it stays behind the game's loading picture until the others have, too
// (coop_start_gate.hpp). False: this game cannot be held there, then shareWait() is asked. Also while there is no AC.
ac6::coopgate::Stage startStage;
void releaseStart() noexcept {startStage.release();}
bool shareGate(bool echo,uint64_t now){
    namespace cg=ac6::coopgate;
    static uint64_t next=0;
    if(!startStage.attached() && startStage.why()==cg::Stage::Why::early && now>=next){
        const bool first=!next,on=startStage.attach(cg::gameTable(),+[](void* step,const void* seconds){startStage.run(step,seconds,GetTickCount64());},
                                                    uint32_t(GetTickCount64())|1u);
        next=now+500;
        static constexpr const char* why[]{"its list is not filled yet","","another version of the game","its list cannot be read","somebody else has it","its list cannot be written"};
        if(first || startStage.why()!=cg::Stage::Why::early) LOGI("Co-op start: the game's last stage of loading can be held=%d %s",on,why[int(startStage.why())]);
    }
    if(!startStage.attached()) return false;
    static cg::Gate gate;
    constexpr int32_t acTest=9100;     // nobody comes along there
    const auto here=startStage.here(ac6::worldends::look(mem::process()).now);
    std::vector<uint64_t> all;
    if(echo){
        // AC6VR_COOP_LATE=<s>, with AC6VR_COOP_PARTNER: the friend that is not there has loaded it so many seconds after this PC
        static const int64_t late=[]{wchar_t option[8]{};return GetEnvironmentVariableW(L"AC6VR_COOP_LATE",option,8)?int64_t(std::max(0,_wtoi(option)))*1000:-1;}();
        if(late<0) return true;
        static cg::Gate other;
        static uint64_t since=0;
        if(here.state!=cg::State::waits) since=0; else if(!since) since=now;
        auto there=here;
        if(since && now-since<uint64_t(late)) there.state=cg::State::loads;
        other.step(there,all,now);
        if(const auto p=other.packet()) (void)gate.hear(ac6::cooppartner::Echo::kPilot,*p);
        all={ac6::cooppartner::Echo::kPilot};
    }else{
        static const bool listens=(steamSquad->shared.push_back([](uint64_t id,std::span<const uint8_t> b){(void)gate.hear(id,b);}),true);
        (void)listens;
        for(const auto id:steamSquad->others()) all.push_back(id);
        if(const auto p=gate.packet()) for(const auto id:all) (void)steamSquad->toss(id,*p);
        if(here.mission==acTest) all.clear();
    }
    startStage.expects(!all.empty(),GetTickCount64());
    gate.step(here,all,now);
    if(gate.open(here.visit)) startStage.open(here.visit);
    for(const auto& w:gate.said()) LOGI("Co-op start: %s",cg::line(w,recordTag).c_str());
    return true;
}
// The older way (coop_start_wait.hpp): who is out of the film at its start first waits for the others in the dark cabin.
// The cabin asks start_hold.hpp. After shareMission(), which keeps missionWatch and friendNews.
void shareWait(bool echo,const scene::Reading& seen,uint64_t now){
    namespace cw=ac6::coopwait;
    static cw::StartWait wait;
    const auto& s=missionWatch.now();
    const bool film=seen.known && (seen.scene || seen.cut);
    const cw::Here here{s.mission,s.load,s.loaded,s.running,seen.known && !seen.loading && !film && seen.control,film,int(s.start)};
    const auto told=[](const ac6::coopnews::Facts& f){
        return cw::Told{f.mission,f.load,f.running,f.outcome==ac6::progress::Outcome::succeeded || f.outcome==ac6::progress::Outcome::abandoned};
    };
    if(echo){
        // AC6VR_COOP_LATE=<s>, with AC6VR_COOP_PARTNER: the friend that is not there is out of his film so many seconds after this PC
        static const int64_t late=[]{wchar_t option[8]{};return GetEnvironmentVariableW(L"AC6VR_COOP_LATE",option,8)?int64_t(std::max(0,_wtoi(option)))*1000:-1;}();
        if(late<0) return;
        static uint64_t ran=0;
        if(!s.running) ran=0; else if(!ran) ran=now;
        auto f=ac6::coopnews::Facts::of(s);
        f.running=ran && now-ran>=uint64_t(late);
        wait.step(here,std::array{ac6::cooppartner::Echo::kPilot},[&](uint64_t){return std::optional(told(f));},now);
    }else{
        static const bool listens=(steamSquad->shared.push_back([](uint64_t id,std::span<const uint8_t> b){(void)wait.hear(id,b);}),true);
        (void)listens;
        const auto all=steamSquad->others();
        wait.step(here,all,[&](uint64_t id)->std::optional<cw::Told>{
            for(const auto& x:friendNews) if(x.id==id && x.facts) return told(*x.facts);
            return {};
        },now);
        if(const auto p=wait.packet()) for(const auto id:all) (void)steamSquad->toss(id,*p);
    }
    ac6::starthold::keep(wait.waits());
    for(const auto& w:wait.said()) LOGI("Co-op start wait: %s",cw::line(w,recordTag).c_str());
}
void flySquad(const scene::Reading& seen,uint64_t now){
    namespace cp=ac6::cooppartner;
    using Flight=cp::Flight<ac6::steamsquad::SteamSquad>;
    static const wchar_t alone=[]{
        wchar_t option[2]{};
        if(GetEnvironmentVariableW(L"AC6VR_COOP_PARTNER",option,2)!=1 || option[0]<L'2' || option[0]>L'3') return L'0';
        const auto which=option[0];
        const bool aloud=GetEnvironmentVariableW(L"AC6VR_COOP_VOICE",option,2)==1 && option[0]==L'1';
        ac6::VoiceLoop::mode=aloud?ac6::VoiceLoop::Mode::Echo:ac6::VoiceLoop::Mode::Quiet;
        LOGI("Co-op echo: on, voice %s",aloud?"through the microphone and the speakers":"not at all");
        return which;
    }();
    // Who has been in no lobby since the start plays alone: nothing of the squad runs in that sortie. AC6VR_COOP_ROW=1: from the start.
    static const bool early=optionSet(L"AC6VR_COOP_ROW");
    if(!squadRuns && steamSquad && (early || steamSquad->room())){
        squadRuns=true;
        LOGI("Co-op work: begun %s",early?"with the rows (AC6VR_COOP_ROW=1)":"in the first lobby");
    }
    if(alone==L'0' && !squadRuns) return;
    shareMission(alone!=L'0',seen.known && !seen.loading && !seen.scene && !seen.cut,now);
    if(!shareGate(alone!=L'0',now)) shareWait(alone!=L'0',seen,now);
    shareCatchUp(seen,alone!=L'0',now);
    static const bool attached=ac6::attachCoopAir();
    // Whoever lies there shut down is shown what hits it, and nothing else comes of it, also of the shots of friends.
    static const bool spared=[]{
        static const auto shown=ac6::coopfire::Shell::gameGlance(ac6::mem::process());
        ac6::hitSpared=+[](uintptr_t part,uintptr_t by,uintptr_t hit){
            if(!ac6::coopAir().desk.spares(ac6::mem::process(),part)) return false;
            if(shown) shown(reinterpret_cast<void*>(part),reinterpret_cast<void*>(by),reinterpret_cast<void*>(hit));
            return true;
        };
        const bool on=ac6::coopfoes::installHits();
        LOGI("Co-op: hits on the own wreck come to nothing=%d, are shown=%d",on,shown!=nullptr);
        return on;
    }();
    (void)spared;
    static cp::Squadron* made=nullptr;
    const auto& m=ac6::mem::process();
    auto& air=ac6::coopAir();
    static uint64_t load=1;
    static bool wasLoading=false;
    static int mission=0;
    if(seen.known){
        if(seen.loading && !wasLoading) ++load;
        wasLoading=seen.loading;
        if(!seen.loading) mission=seen.mission.value_or(0);
    }
    const bool out=mission>0 && mission!=Flight::kGarage;
    shareStart(uint32_t(load),out?mission:0);
    static bool menuBefore=false;                              // worldRuns() is of the picture before: with friends here the first of a menu counts
    const bool menuNew=seen.paused && !menuBefore && made && made->company();
    menuBefore=seen.known && seen.paused;
    const bool runs=seen.known && !seen.loading && !seen.scene && !seen.cut && (!seen.paused || menuNew || air.worldRuns());  // also while the own AC is down
    const bool playing=runs && seen.control;
    const auto clock=+[]{return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());};
    const auto spawn=+[](const ac6::mem::Memory& memory,ac6::downed::Burst b){return ac6::downed::spawn(memory,b);};
    static uint64_t logged=0;
    const bool say=now-logged>(alone==L'0'?5000u:1000u);
    if(say) logged=now;
    // Only the friends' shells, never the local wreck or an enemy. Read the
    // attack before the visual effect, and leave the hit and the network alone.
    static ac6::coopfire::KickCue kicks;
    static const auto glance=ac6::coopfire::Shell::gameGlance(m);
    static const auto onFriend=glance ? +[](void* part,void* by,void* hit){
        kicks.observe(ac6::mem::process(),uintptr_t(by),uintptr_t(hit),GetTickCount64());
        glance(part,by,hit);
    } : nullptr;
    // The own arms as the last pair showed them (moveArms), for the friends.
    const auto own=[]{return cp::Arms::own(ac6::arms::mailbox(),ac6::arms::clockNow());};
    cp::Squadron* acs=nullptr;
    coopNow={};
    if(alone!=L'0'){
        static cp::Echo echo(m,cp::Puppet::gameReset(m),clock,spawn);
        static const bool presses=[&]{const bool on=cp::Puppet::gameEnds(m)!=nullptr;LOGI("Co-op echo: its buttons are pressed by the game=%d",on);return on;}();
        (void)presses;
        acs=&echo.acs();
        if(!made && attached) acs->onGameThread();
        if(!made) acs->traces(own);
        if(!made) swapsHands(*acs);
        if(!made) staggersFriends(*acs);
        if(!made) acs->arms(cp::Echo::kSelf,ac6::allylock::board(),onFriend,ac6::coopfire::gameTables());
        // AC6VR_COOP_AHEAD=<m>: that pilot stands in front, where the own weapons can reach it
        static const float ahead=[]{wchar_t option[8]{};return GetEnvironmentVariableW(L"AC6VR_COOP_AHEAD",option,8)?std::clamp(float(_wtof(option)),0.f,300.f):0.f;}();
        echo.ahead=ahead;
        echo.holds=ac6::allylock::board().on();
        // AC6VR_COOP_WRECK=<s>,<s>: that pilot is shot down from the first to the second, counted from when its AC is there
        const auto window=[](const wchar_t* name){
            wchar_t option[32]{};
            const auto n=GetEnvironmentVariableW(name,option,32);
            wchar_t* end=nullptr;
            const double from=n && n<32?wcstod(option,&end):-1;
            const double to=end && *end==L','?wcstod(end+1,nullptr):-1;
            return from>=0 && to>from && to<=600?std::array<uint64_t,2>{uint64_t(from*1000),uint64_t(to*1000)}:std::array<uint64_t,2>{};
        };
        // AC6VR_COOP_SWAP=<s>,<s>: that pilot has the other weapon of its bay in the right hand meanwhile
        static const std::array<uint64_t,2> wreck=window(L"AC6VR_COOP_WRECK"),swap=window(L"AC6VR_COOP_SWAP");
        // AC6VR_COOP_STUNNED=<s>,<s>: that pilot tells of a full strain gauge meanwhile (test runs of AC6VR_COOP_STUN)
        static const std::array<uint64_t,2> stunned=window(L"AC6VR_COOP_STUNNED");
        // In a prepared AC TEST the pause of the preparation lies somewhere in between: there from the start of the record.
        echo.bay=swap[1]!=0;
        echo.wreck.ms=!acTestOperation || operationRecord.running(now)?wreck:std::array<uint64_t,2>{};
        echo.swap.ms=!acTestOperation || operationRecord.running(now)?swap:std::array<uint64_t,2>{};
        echo.stun.ms=!acTestOperation || operationRecord.running(now)?stunned:std::array<uint64_t,2>{};
        echo.step(playing && out && (!acTestOperation || operationRecord.running(now)),load,mission);
        const uint64_t others[]{cp::Echo::kPilot};
        hearAllyLocks(*acs,others,load,now,[](uint64_t){return std::wstring(L"ECHO");});
        if(out) coopNow={2,1,mission,{cp::Echo::kPilot}};
        static const bool strains=optionSet(L"AC6VR_COOP_STRAIN");
        if(strains){echoFoes(echo.partner(),mission,runs && out?uint32_t(load):0,out,say);echoFell(mission,runs && out?uint32_t(load):0,now,say);}
        // How far the second AC gets by the requests alone (the first 8 s of play), and then with the correction.
        static uint64_t walked=0,step=now;
        if(playing && echo.partner()) walked+=std::min<uint64_t>(now-step,100);
        step=now;
        const bool led=alone!=L'2' || walked>8000;
        acs->steers(led);
        // AC6VR_COOP_RAWBOOST=1: the boost request goes out as the controller wrote it. And what decides how the two ACs
        // move, every second and whenever it changes (build/tmp/ws-coop/friend/MOVEMENT.md).
        static const bool rawBoost=GetEnvironmentVariableW(L"AC6VR_COOP_RAWBOOST",nullptr,0)>0;
        acs->holdsBoost(!rawBoost);
        if(const auto me=ac6::mem::localPlayer(m),other=echo.partner();me && other){
            static cp::Posture was[2];
            const cp::Posture is[2]{cp::posture(m,me),cp::posture(m,other)};
            if(say || !is[0].same(was[0]) || !is[1].same(was[1]))
                LOGI("Co-op posture: raw=%d own mode=%d on=%d held=%d kind=%d state=%d motion=%d player=%d en=%.0f | partner mode=%d on=%d held=%d kind=%d state=%d motion=%d player=%d en=%.0f",
                     rawBoost,is[0].mode,is[0].on,is[0].held,is[0].kind,is[0].state,is[0].motion,is[0].player,double(is[0].en),
                     is[1].mode,is[1].on,is[1].held,is[1].kind,is[1].state,is[1].motion,is[1].player,double(is[1].en));
            was[0]=is[0];was[1]=is[1];
        }
        // AC6VR_COOP_NUDGE=1: and then, does it go where it is asked to, and turn?
        static const bool nudge=GetEnvironmentVariableW(L"AC6VR_COOP_NUDGE",nullptr,0)>0;
        echo.nudges=nudge && led && playing;
        if(const auto l=echo.look()) LOGI("Co-op echo way: t=%.2f aside=%.0f turn=%.0f off=%.2f m turned=%.1f deg at=%.2f,%.2f,%.2f",l->ms/1000.,double(l->asked.aside),double(l->asked.turn*57.29578f),
                                          double(l->off),double(l->turn*57.29578f),double(l->at.x),double(l->at.y),double(l->at.z));
        if(say) LOGI("Co-op echo: here=%d failed=%d sent=%u heard=%u led=%d off=%.2f m paint=%d",echo.partner()!=0,echo.failed(),echo.sent,echo.heard,led,double(echo.drift().value_or(-1.f)),int(acs->painted(cp::Echo::kPilot)));
    }else{
        static cp::Squadron pilots(m,cp::Puppet::gameReset(m),clock,spawn);
        static const bool presses=[&]{const bool on=cp::Puppet::gameEnds(m)!=nullptr;LOGI("Co-op friends: their buttons are pressed by the game=%d",on);return on;}();
        (void)presses;
        static Flight flight(*steamSquad,pilots);
        acs=&pilots;
        if(!made && attached) acs->onGameThread();
        if(!made) acs->traces(own);
        if(!made) swapsHands(*acs);
        if(!made) staggersFriends(*acs);
        if(!made) acs->arms(steamSquad->self(),ac6::allylock::board(),onFriend,ac6::coopfire::gameTables());
        flight.step(playing,load,mission);
        for(const auto& x:friendNews) acs->news(x.id,x.aloft,x.home);   // a film of a minute does not take them away
        {
            std::vector<uint64_t> others;
            for(const auto& p:flight.flyingWith()) others.push_back(p.id);
            hearAllyLocks(*acs,others,load,now,[](uint64_t id){return steamSquad->name(id);});
        }
        steamSquad->radio(ac6::lobbyEar().get().listens,out?mission:0);
        const auto deaf=steamSquad->deaf();
        ac6::voiceExchange().mute(deaf);
        if(out) coopNow={steamSquad->self(),steamSquad->room(),mission,steamSquad->nearby(mission)};
        shareFoes(pilots,mission,runs && out,say,now);
        if(out) recordFlight(*acs,mission,load,playing,say,now);
    }
    // START closes the pause menu, also while the world goes on behind it (coop_pause_native.hpp).
    static std::atomic<unsigned> starts{};
    if(!made && attached) ac6::onStart=+[]{ac6::cooppause::startDown(ac6::mem::process(),ac6::cooppause::ticks());++starts;};
    static unsigned startsTold=0;
    if(const auto n=starts.load();n!=startsTold && out){
        startsTold=n;
        if(n<=200) LOGI("Pause button read by the game: %u times, menu=%d down=%d friends=%u",n,int(sceneNow.known && sceneNow.paused),int(ac6::coopAir().own().down),acs->company());
    }
    if(!made){
        made=acs;
        if(attached) ac6::coopGameWork[0]=+[]{ownThread=GetCurrentThreadId();made->work();if(catchUp) catchUp->work(GetTickCount64());};
        ac6::arms::others().store(+[](uintptr_t models,uintptr_t holder,int64_t when){
            made->pose(models,holder,when,ac6::arms::detail::syncLocal);
        },std::memory_order_release);
    }
    // As long as the origin of the world cannot be read nothing of the co-op reads or writes a place (coop_origin.hpp). Said once.
    static unsigned lost=0;
    if(say) lost=playing && ac6::coopplace::moves(m)?lost+1:0;
    if(say && lost==2){
        ac6::mem::Vec3 raw{};
        const auto block=ac6::origin::detail::blockInfo(m);
        if(block) (void)ac6::mem::get(m,block+ac6::origin::off::Info_Origin,raw);
        LOGI("Co-op: the origin of the world cannot be read, nothing is placed. block=%d origin=%.3f %.3f %.3f",block!=0,double(raw.x),double(raw.y),double(raw.z));
    }
    if(say && acs->company()) LOGI("Co-op fire: hits shown on friends=%llu missiles let go=%u",ac6::coopfire::Shell::hits(),acs->cut());
    if(say) for(const auto id:coopNow.others) LOGI("Co-op fire: apart=%d. Allies can be hit: %s",acs->armed(id),acs->armed(id)?"yes":"no");
    const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    // Beside the starter: A on the gamepad or Z, unless a menu stands that takes the button. The one way in the game's own view, and for
    // a headset that has gone in the middle of a mission. In the cabin the same press sends the pilot's hands to the starter instead
    // (Display::startPresses).
    const bool byHand=ac6::viewmode::cockpit() && display && display->startsByPress();
    const ac6::coopdown::PadRestart::Pad button{ac6::padHeld(),runs && !seen.paused && !byHand,
        ac6::background::focused(nullptr)?int(ac6::menuinput::key(int(MapVirtualKeyW(ac6::desktop::startKey,MAPVK_VK_TO_VSC)),now)):-1};
    auto company=attached && out?acs->company():0u;
    const bool audible=company && runs && !air.own().down;
    const auto when=GetTickCount64();
    const bool kick=kicks.take(when,audible);
    const auto impact=ac6::spark::player().kickFrame(when,audible,kick,kick && ac6::ownsound::table().ready());
    if(kick) LOGI("Co-op kick on friend: %s event=%u playing=%u",impact.playing?"started":
        impact.what==ac6::spark::Player::Said::NoPlace?"no listener":impact.what==ac6::spark::Player::Said::NoEngine?"no engine":
        impact.what==ac6::spark::Player::Said::Resting?"held":"refused",impact.event,impact.playing);
    auto friends=acs->friends();
    // While nobody knows whether the host comes back, who is shot down has not lost the mission (coop_home.hpp).
    if(attached && out && hostWatch().holds() && !air.fell()){company=std::max(company,1u);friends.up=std::max(friends.up,1u);}
    // When the whole squad is down a guest does not lose it by himself: he waits for what the host chooses (CoopAir::step). Unless the way
    // home without the host is closed: then he has the game's own question, as a pilot alone.
    const bool guest=alone!=L'0'?testHost()!=0:steamSquad->crew()>0 && steamSquad->leader() && steamSquad->leader()!=steamSquad->self();
    // The host is gone and the squad with it (BACKLOG 224): on the way home already, also once the room is left.
    const bool leaves=[](const auto& w){if constexpr(requires{w.disbands();}) return bool(w.disbands());else return false;}(hostWatch());
    const bool kept=attached && out && ((guest && !hostWatch().view().hand) || hostWatch().holds() || leaves);
    const auto cabin=air.step(m,ns,load,company,friends,display?display->starterHands():std::nullopt,button,kept);
    acs->waits(cabin.progress);
    static unsigned shutBefore=0;
    if(const auto n=air.windowsShut();n!=shutBefore){shutBefore=n;LOGI("Co-op windows: %u that would stop the world of this PC alone cannot open, friends=%u",n,company);}
    static unsigned swaps=0;
    static unsigned stuns=0;
    if(const auto n=acs->staggered();n!=stuns){stuns=n;LOGI("Co-op friend's stagger: begun=%u",n);}
    if(const auto [n,mark]=acs->swapped();n!=swaps){swaps=n;LOGI("Co-op weapon bay: swapped=%u, mark of the motion before=%u after=%u",n,mark/256,mark%256);}
    shareTags(*acs,runs && out,[&](uint64_t id){return alone!=L'0'?std::wstring(L"ECHO"):steamSquad->name(id);});
    if(display) display->showReboot({cabin.active,cabin.ready,cabin.queued,cabin.progress,cabin.press,cabin.lost,cabin.obeys});
    // The alert of the cabin about a friend's lock, as a line in the game's own view. What is said of the host or of the own
    // restart goes first.
    if(display && runs && !ac6::viewmode::cockpit() && !cabin.active && ac6::coopnotice::board().view().text.empty())
        if(const auto v=ac6::allylock::board().view();v.left>0)
            display->notice(ac6::viewnotice::friendLock(v.name,ac6::coopnative::japanese(m)));
    shareFighters(alone!=L'0',playing && out,out?mission:0,load,now);
    if(alone==L'3'){
        static uint64_t played=0,readyAt=0,before=now;
        static bool shot=false;
        static const auto given=[](const wchar_t* name,uint64_t usual){
            wchar_t option[4]{};
            const auto n=GetEnvironmentVariableW(name,option,4);
            const int seconds=n>0 && n<3?_wtoi(option):0;
            return seconds>=2 && seconds<=60?uint64_t(seconds)*1000:usual;
        };
        static const uint64_t shotAt=given(L"AC6VR_COOP_SHOT",4000),press=given(L"AC6VR_COOP_PRESS",2000);
        // In an AC TEST only while the sortie is recorded: the world runs behind the menus of its preparation too.
        if(playing && out && acs->company() && (!acTestOperation || operationRecord.running(now))) played+=std::min<uint64_t>(now-before,100);
        before=now;
        if(!shot && played>shotAt){shot=true;air.desk.shoot();}
        if(!cabin.ready) readyAt=0;
        else if(!readyAt) readyAt=now;
        else if(now-readyAt>press) air.press();
    }
    if(say) for(const auto id:coopNow.others) if(const auto arm=acs->traced(id);arm && (arm->weight[0]>0 || arm->weight[1]>0))
        LOGI("Co-op arms: known=%d/%d weight=%.2f/%.2f",arm->valid[0],arm->valid[1],double(arm->weight[0]),double(arm->weight[1]));
    if(display && cabin.ready && !cabin.queued && display->restartOverdue()){LOGW("Co-op: the hands did not get to the starter, restarted without them");air.press();}
    // The normal view of the monitor shows no hand on the starter: the held button is the push itself.
    if(viewmode::desktop() && !viewmode::cockpit() && display && cabin.ready && !cabin.queued && display->starterHeld()) air.press();
    static int shown=-1;
    const int state=int(cabin.active)|int(cabin.ready)<<1|int(cabin.queued)<<2|int(air.worldRuns())<<3|int(100*cabin.progress)/20<<4|int(cabin.lost)<<8|int(cabin.obeys)<<9;
    if(state!=shown){
        shown=state;
        LOGI("Co-op cabin: attached=%d friends=%u down=%d standby=%d%% ready=%d queued=%d menu without pause=%d tick=%llu all down=%d the host chooses=%d",attached,
             acs->company(),cabin.active,int(100*cabin.progress),cabin.ready,cabin.queued,air.worldRuns(),now,cabin.lost,cabin.obeys);
    }
}
// The voice of the squad for the pair that begins, before its first eye (Display takes it from voiceExchange()).
void stageCoop(int64_t time){
    // Everybody of the lobby, also those who are in the garage. In the garage and in AC TEST the lobby has the voice.
    if(const auto v=ac6::lobbyVoice().get();v.room){
        std::array<uint64_t,3> others{};
        for(unsigned i=0;i<v.count;++i) others[i]=v.others[i].id;
        if(v.place==ac6::LobbyVoice::Place::Mission && v.count)
            ac6::coopAir().voice(v.self,v.room,v.mission,std::span(others).first(v.count),time,healthNow);
        else ac6::coopAir().silence(time);
    }
    else if(coopNow.room && !coopNow.others.empty()) ac6::coopAir().voice(coopNow.self,coopNow.room,coopNow.mission,coopNow.others,time,healthNow);
    else if(coopNow.self || squadRuns) ac6::coopAir().silence(time);
}
// What the game shows right now (ac6_scene.hpp), once per presented frame. One log line
// per change. AC6VR_SCENE=0 leaves cinema and the cold cabin to F4 and F6 as before.
// The cutscenes of a mission in a squad: only the host skips, for everybody (coop_skip.hpp, docs/coop_skip.md).
// AC6VR_TEST_SKIP=1, test runs on one PC only: a host who is not there skips each of them 8 s after it began here.
void shareSkip(uint64_t now){
    namespace cs=ac6::coopskip;
    static const bool stand=[]{wchar_t option[2]{};return GetEnvironmentVariableW(L"AC6VR_TEST_SKIP",option,2)==1 && option[0]==L'1';}();
    if(!squadRuns && !stand) return;
    static cs::Skips skips(uint32_t(now)|1);
    static cs::Grip grip;
    static ac6::progress::Watch watch;
    const auto& m=mem::process();
    if(stand) (void)watch.update(m);
    const auto& at=(stand?watch:missionWatch).now();
    const bool garage=at.mission==ac6::start::garage;
    const auto seen=cs::look(m);
    uint64_t self=1,host=2;
    std::vector<uint64_t> others;
    if(stand){
        static cs::Skips away(1);
        static uint64_t since=0;
        static int32_t film=0;
        if(!garage) others={host};
        if(const int32_t n=seen.film && seen.film->camera?seen.film->number:0;n!=film){film=n;since=now;}
        auto there=seen;
        if(there.film){there.film->asked=film && now-since>8000;there.film->over=false;}
        const std::array<uint64_t,1> friends{self};
        (void)away.step({at.mission,at.load,garage,host,host,friends},there,now);
        if(const auto p=away.packet()) (void)skips.hear(host,true,*p);
    }else{
        static const bool listens=(steamSquad->shared.push_back([](uint64_t id,std::span<const uint8_t> b){(void)skips.hear(id,id==steamSquad->leader(),b);}),true);
        (void)listens;
        self=steamSquad->self();
        host=steamSquad->leader();
        others=steamSquad->others();
    }
    bool press=buttonsHeld();
    if(DWORD front=0;seen.film && !press && GetWindowThreadProcessId(GetForegroundWindow(),&front) && front==GetCurrentProcessId())
        for(const int key:{VK_SPACE,VK_RETURN,VK_ESCAPE,VK_LBUTTON}) press|=(GetAsyncKeyState(key)&0x8000)!=0;
    const auto want=skips.step({at.mission,at.load,garage,self,host,others,press},seen,now);
    const auto did=grip.step(m,seen,want);
    if(did!=cs::Grip::Did::nothing) LOGI("Co-op cutscene: %s number=%d tick=%llu",cs::name(did),seen.film?seen.film->number:0,now);
    if(!stand) if(const auto p=skips.packet()) for(const auto id:others) (void)steamSquad->toss(id,*p);
    static bool noted=false;
    if(want.note!=noted){noted=want.note;LOGI("Co-op cutscene: host only shown=%d tick=%llu",noted,now);}
    if(display) display->skipNote(want.note);
    testEyes.skipNote=want.note;
    testEyes.skipJapanese=ac6::coopnative::japanese(m);
}
void followPanel(bool sortie,uint64_t now);     // the lever of the volume, below
// Where no AC is flown the two sticks pressed in are SELECT and START (menu_press.hpp): outside a sortie, in every film, also one of a
// mission, and while a mission comes or goes. Not in the pause menu of a sortie, nor once the own AC is down in one.
bool thumbsAshore(const scene::Reading& seen,bool menu,bool end){
    const bool on=menu && (seen.cut || seen.film || (!seen.paused && (end || !seen.control || seen.mission.value_or(-1)<=0 || seen.mission==ac6::start::garage)));
    static bool told=false;
    static unsigned lines=0;
    if(on!=told){
        told=on;
        if(lines++<200) LOGI("%s",on?"Sticks pressed in: left=SELECT right=START":"Sticks pressed in: the game's");
    }
    return on;
}
void followScene(){
    static scene::Reader reader;
    static scene::Follower follower;
    static const ac6::start::Table table=[]{
        auto t=ac6::start::load(std::filesystem::path(folder)/L"AC6VR.mission.txt");
        LOGI("Mission starts: %zu lines of the player, %d skipped",t.rules.size(),t.skipped);
        wchar_t cold[2]{};
        if(GetEnvironmentVariableW(L"AC6VR_COLD_TEST",cold,2)==1 && cold[0]==L'1'){t.coldTest();LOGI("AC TEST begins dark: a start for a test");}
        return t;
    }();
    // Cutscenes in which a copy of the own AC plays: from the seat in that copy (scene_copy.hpp). AC6VR_CUT_COPY=1 or 0 says otherwise.
    static constexpr bool kCopySeat=true;
    static const bool enabled=[]{
        wchar_t option[2]{};
        const bool on=GetEnvironmentVariableW(L"AC6VR_SCENE",option,2)!=1 || option[0]!=L'0';
        if(GetEnvironmentVariableW(L"AC6VR_CUT_COPY",option,2)==1?option[0]==L'1':kCopySeat) reader.fits=&ac6::scene::copyFits;
        ac6::scene::copySeat.store(reader.fits!=nullptr,std::memory_order_relaxed);
        LOGI("Scene follow: a copy of the own AC is sat in=%d",reader.fits!=nullptr);
        // AC6VR_TEST_FILM=1, test runs only: the overlay film in the opening of AC TEST counts as a
        // film of the story, so the way to the panel and back runs without a mission.
        reader.sharedFilms=GetEnvironmentVariableW(L"AC6VR_TEST_FILM",option,2)==1 && option[0]==L'1';
        LOGI("Scene follow: enabled=%d test film=%d",on,reader.sharedFilms);
        if constexpr(options::madeRow(options::Cutscenes)) LOGI(AC6VR_CUTSCENES_TOLD);   // these words are in the add-on only with the row
        return on;
    }();
    if(!enabled) return;
    const auto now=GetTickCount64();
    auto seen=reader.read(mem::process());
    seen.bare=ac6::camerasearch::order.bare();
    sceneNow=seen;
    static scene::Hands hands;
    scene::piloted.store(hands.step(seen,now,ac6::coopAir().own().down),std::memory_order_relaxed);
    scene::Director::Config how;
    how.ride=cutscenesWanted && !viewmode::desktop(); // on a monitor a cutscene is the game's own picture
    how.open=!viewmode::desktop();
    how.cabin=ac6::viewmode::cockpit();
    const auto step=follower.step(seen,now,table,how);
    // The slow motion at a named enemy's end is the game's own. With friends in the mission it is ended at once.
    if(seen.known){
        static ac6::slow::Watch slowMotion;
        static unsigned slowLines=0;
        using Event=ac6::slow::Watch::Event;
        const auto s=slowMotion.step(mem::process(),coopNow.room && !coopNow.others.empty(),seen.mission==ac6::start::garage);
        ac6::slow::shared.store(slowMotion.together(),std::memory_order_relaxed);
        if(s.event!=Event::none && slowLines++<200)
            LOGI("Slow motion: %s, speed %.2f for %.2f s at=%llu",s.event==Event::began?"began":s.event==Event::over?"over":"ended for the co-op",
                 s.clock.factor,s.clock.left,now);
    }
    static int cutscene=0;
    static unsigned cutscenes=0;
    if(seen.cut && seen.cutscene && seen.cutscene!=cutscene && cutscenes++<200)
        LOGI("Cutscene: %08d own AC=%d from the seat=%d at=%llu",seen.cutscene,seen.own,step.riding,now);
    // Cut by cut: whether the AC plays itself there, or is a copy or away (OwnCut).
    static int played=-1;
    static unsigned roles=0;
    const int itself=seen.cut && seen.cutscene && seen.own?int(!seen.away):-1;
    if(itself>=0 && (itself!=played || seen.cutscene!=cutscene) && roles++<200)
        LOGI("Cutscene: %08d the AC itself=%d from the seat=%d at=%llu",seen.cutscene,itself,step.riding,now);
    played=itself;
    // Nothing is drawn around the seat (scene_step.hpp, Stage).
    static bool bare=false;
    static unsigned bares=0;
    if(follower.bare()!=bare && (bare=!bare) && bares++<200)
        LOGI("Cutscene: %08d nothing is drawn around the seat, the game's own camera from here pictures=%u at=%llu",seen.cutscene,seen.bare,now);
    cutscene=seen.cut?seen.cutscene:0;
    static int logged=-1;
    static unsigned lines=0;
    const int state=int(seen.known)|int(seen.cut)<<1|int(seen.loading)<<2|int(seen.paused)<<3|int(seen.control)<<4|int(seen.scene)<<5|int(seen.film)<<6;
    ac6::crashnote::scene.put(seen.mission.value_or(-1),state);
    static int mission=0;
    // GameMan's two numbers side by side: +0x1C the mission the game is in, +0x18 the one it was asked for
    // (0.4 s of a change). The sortie goes by the first; story missions have not been measured yet.
    // The checkpoint tells a new start from a resumed one (mission_start.hpp), so far from the code only.
    static ac6::start::Game asked;
    if(seen.game){
        const auto& g=*seen.game;
        static unsigned changes=0;
        if((g.mission!=asked.mission || g.request!=asked.request || g.savedMission!=asked.savedMission || g.savedMap!=asked.savedMap) && changes++<400)
            LOGI("Mission number: mission(+1C)=%d request(+18)=%d checkpoint=%d map=%d at=%llu",g.mission,g.request,g.savedMission,g.savedMap,now);
        asked=g;
    }
    if(((state!=logged || seen.mission.value_or(-1)!=mission) && lines<400) || step.sortie || step.cinema!=scene::Edge::none){
        logged=state;
        mission=seen.mission.value_or(-1);
        ++lines;
        LOGI("Scene: known=%d scene=%d cut=%d loading=%d paused=%d control=%d ap=%d cinema=%d sortie=%d at=%llu film=%d mission=%d",
             seen.known,seen.scene,seen.cut,seen.loading,seen.paused,seen.control,seen.ap.value_or(-1),
             follower.inCinema(),step.sortie,now,seen.film,mission);
    }
    if(step.sortie) sortieAt=now;
    if(step.sortie) LOGI("Sortie: mission=%d power=%s why=%s",follower.last.mission,step.cold?"cold":"running",
                         ac6::start::name(follower.last.why));
    static controllers::Menus menus;
    static ac6::progress::FinalPage finalPage;
    static bool ended=false;
    const bool end=seen.known && finalPage.step(mem::process(),now,seen.loading);
    if(end!=ended){
        ended=end;
        static unsigned pages=0;
        if(pages++<100) LOGI("End of the mission: page=%d control=%d ap=%d at=%llu",end,seen.control,seen.ap.value_or(-1),now);
    }
    static mastervolume::Sortie sortieOn;
    followPanel(sortieOn.step({seen.known,step.sortie,seen.loading,end,seen.mission.value_or(0)},now),now);
    const bool menu=menus.step(seen,now,end);
    static ac6::PageWait pageWait;
    static bool awaited=false;
    const bool awaits=pageWait.step(menu,seen.paused || seen.cut || seen.film || end,finalPage.tells(),now);
    if(awaits!=awaited){
        awaited=awaits;
        static unsigned waits=0;
        if(waits++<100) LOGI("Menu of the end: %s at=%llu",awaits?"awaited, no UI over a cabin that is shut down":"no longer awaited",now);
    }
    if(display){
        display->follow(step);
        if(seen.known && seen.loading) display->leaves();
        display->menus(menu,seen.paused,thumbsAshore(seen,menu,end));
        display->awaitsPage(awaits);
        display->hush(seen.paused || seen.loading);
    }
    seatstart::said.put(step,display && display->unstarted());     // the seat stands level while a sortie begins (seat_start.hpp)
    rehearseVitals(now,follower.inCinema());
    trialSquad(seen,now);
    speakInLobby(end);
    keepAllyLock(seen,now);
    flySquad(seen,now);
    tourStarts(seen,now);
    shareSkip(now);
}
// Flat panel or stereo (scene_view.hpp), once per presented frame, from what followScene() read last.
// Without a reading (AC6VR_SCENE=0, another version) it is the 360-present check alone, as before.
// AC6VR_AUTO_VIEW=0 does the same with the reading on.
scene::View followView(bool permit,const Observed& obs){
    static scene::Switcher switcher;
    static const bool enabled=[]{
        wchar_t option[2]{};
        const bool on=GetEnvironmentVariableW(L"AC6VR_AUTO_VIEW",option,2)!=1 || option[0]!=L'0';
        LOGI("View follow: enabled=%d",on);
        return on;
    }();
    if(!enabled) return {};
    const auto now=GetTickCount64();
    const auto& p=obs.base.position;
    const auto view=switcher.step(sceneNow,permit,wasArmed,now,
        obs.reads==1 && obs.base.usable()?std::optional(scene::Place{p.x,p.y,p.z}):std::nullopt);
    static scene::View logged;
    static bool loggedPermit=false;
    static unsigned lines=0;
    if((view.flat!=logged.flat || view.calm!=logged.calm || permit!=loggedPermit) && lines<400){
        logged=view;
        loggedPermit=permit;
        ++lines;
        LOGI("View: permit=%d panel=%s calm=%u keep=%d steady=%u at=%llu",permit,scene::name(view.flat),view.calm,
             view.keepSeat,steady,now);
    }
    return view;
}
// How even the camera is around a load and between the garage's pages: the evidence for the
// short wait in scene_view.hpp. One line when a calm of 10 presents or more ends, one when 45 are reached.
void logCalm(unsigned before,unsigned reads,unsigned writes,float fov){
    static unsigned lines=0;
    if(lines>=600 || !(steady==45 || (!steady && before>=10))) return;
    ++lines;
    if(steady) LOGI("Camera calm: 45 presents at=%llu",GetTickCount64());
    else LOGI("Camera calm: ended after %u%s read=%u write=%u fov=%.3f at=%llu",before,before>=360?"+":"",reads,writes,
              double(fov),GetTickCount64());
}
void logSwitches(const Observed& obs){
    // Change log only. The switch itself runs inside the camera write.
    static const char* coreExterior="idle";
    static unsigned coreLines=0;
    if(obs.coreExterior!=coreExterior && coreLines<200){
        LOGI("Core exterior: %s -> %s",coreExterior,obs.coreExterior);
        coreExterior=obs.coreExterior;
        ++coreLines;
    }
    static const char* nearFade="idle";
    static unsigned fadeLines=0;
    if(obs.nearFade!=nearFade && fadeLines<200){
        LOGI("Near fade: %s -> %s",nearFade,obs.nearFade);
        nearFade=obs.nearFade;
        ++fadeLines;
    }
}
// Once per present, right after consume(): the camera the picture was drawn with, and its pair (picture_pose.hpp).
void followPicture(const Observed& obs){
    static const int set=[]{
        wchar_t v[4]{};
        const auto n=GetEnvironmentVariableW(L"AC6VR_PICTURE_POSE",v,4);
        return n && n<4?_wtoi(v):-1;
    }();
    static uint64_t told{};
    const auto now=GetTickCount64();
    const auto tell=[&]{
        char line[400];
        const auto counts=pictureLine.take();
        if(!counts.presents) return;
        picture::text(counts,pictureLine.ahead(),pictureMatched,line,sizeof line);
        LOGI("%s at=%llu",line,now);
    };
    if(const bool on=picture::matching(set,now);on!=pictureMatched){
        tell();told=now;
        pictureMatched=on;
        LOGI("Picture pose: %s at=%llu",on?"the picture's own":"the newest",now);
    }
    pictureLine.wrote(obs.drawn,obs.eyeWritten);
    const auto found=pictureLine.find([](auto&& take){
        using Take=std::remove_reference_t<decltype(take)>;
        ReplayStereoSceneCameras(&take,[](void* to,const float* view,const float* place){
            const Camera c{{view[0],view[1],view[2]},{view[4],view[5],view[6]},{view[8],view[9],view[10]},{place[0],place[1],place[2]}};
            return (*static_cast<Take*>(to))(c);
        });
    },pictureMatched);
    // The headset's frame, or without one the last picture that was asked for.
    const XrTime shown=display?display->frameTime():obs.drawn?obs.drawn->time:0;
    picturePair=found.pair && shown>0?std::optional(found.pair->shownAt(shown)):std::nullopt;
    pictureEye=found.eye;
    if(now-told>=5000){tell();told=now;}
}
// What the session record keeps ten times a second (hmd_record.hpp). Reads only.
constexpr char kRecordColumns[]=
    "frame\tstage\tarmed\tsent\tflat\tpairs\tframes\tslowest_ms\tdisplay_time\tcinema\t"
    "head_x\thead_y\thead_z\thead_qx\thead_qy\thead_qz\thead_qw\tseat_qx\tseat_qy\tseat_qz\tseat_qw\t"
    "eye_x\teye_y\teye_z\teye_fx\teye_fy\teye_fz\teye_ux\teye_uy\teye_uz\t"
    "cam_x\tcam_y\tcam_z\tcam_fx\tcam_fy\tcam_fz\tcam_ux\tcam_uy\tcam_uz\tcam_fov\t"
    "body\tcore_exterior\tnear_fade\tpad\tlx\tly\trx\try\tlt\trt\tbuttons";
template<class Pace> std::string stateColumns(const Pace& pace,const Observed& obs,int stage,bool armed,bool sent,bool flat,bool cinema,
                                              const XINPUT_GAMEPAD* pad){
    hmdrecord::Recorder::Line line;
    line.whole(frames).whole(stage).whole(armed).whole(sent).whole(flat).whole(submitted)
        .whole(pace.frames()).add(pace.slowest());
    if(picturePair){
        const auto& p=*picturePair;
        const auto& v=p.eye[0].view.pose;
        const auto q=p.board().orientation;     // of the cabin as it is seen
        const auto& c=p.eye[0].camera;
        line.whole(p.time).whole(cinema).vec(v.position).vec(v.orientation).add(v.orientation.w).vec(q).add(q.w)
            .vec(c.position).vec(c.forward).vec(c.up);
    } else line.whole(0).whole(cinema).none(20);
    line.vec(obs.base.position).vec(obs.base.forward).vec(obs.base.up).add(obs.fov)
        .word(!obs.writes?"no-write":*obs.bodyIssue?obs.bodyIssue:"torso").word(obs.coreExterior).word(obs.nearFade)
        .whole(pad!=nullptr);
    if(pad) line.whole(pad->sThumbLX).whole(pad->sThumbLY).whole(pad->sThumbRX).whole(pad->sThumbRY)
                .whole(pad->bLeftTrigger).whole(pad->bRightTrigger).whole(pad->wButtons);
    else line.none(7);
    return line.str();
}
void recordState(hmdrecord::Recorder& to,uint64_t now,const Observed& obs,int stage,bool armed,bool sent,bool flat,bool cinema,
                 const XINPUT_GAMEPAD* pad){
    if(picturePair) to.eyes(now,picturePair->eye[0].view,picturePair->eye[1].view);
    to.row(now,stateColumns(to,obs,stage,armed,sent,flat,cinema,pad));
}
// The cabin's power-up sound (boot_sound.hpp), at the starter.
void tellBoot(const boot::Player::Said& s,const char* why){
    using Said=boot::Player::Said;
    if(s.what==Said::Ended) LOGI("Boot sound ended: playing=%u ms=%llu",s.playing,s.ms);
    else if(s.what!=Said::Nothing) LOGI("Boot sound: %s choice=%d event=%u playing=%u listeners=%u gain=%.1f volume=%.3f by=%s",
        s.what==Said::Started?"started":s.what==Said::Silent?"off":s.what==Said::NoEngine?"no sound engine":"refused",
        s.choice,s.event,s.playing,s.listeners,s.gain,s.volume,why);
}
// Every sound of the MOD, one line each (sound_gate.hpp), and how loud it is in all, once a second (sound_level.hpp).
void tellSounds(){
    static bool on;
    if(std::exchange(on,true)) return;
    soundgate::listener=[](const soundgate::Told& t){
        LOGI("MOD sound: %s %s event=%u playing=%u gain=%.2f table=%+.1f dB ms=%d%s%s",soundgate::rule(t.kind).name,soundgate::name(t.what),t.event,t.playing,t.gain,
             t.playing && t.what==soundgate::Told::Started?t.decibels:0.f,t.ms,t.more?" and before it, untold: ":"",t.more?std::to_string(t.more).c_str():"");
    };
    if(!soundlevel::wanted()) return;
    std::thread([]{
        soundlevel::follow([](const soundlevel::Line& l){
            const auto& e=boot::player().sound();
            float set=-1;
            if(e.usable() && e.initialized()){
                set=1;
                for(const auto id:boot::kVolumes) set*=e.whole(id,1);
            }
            LOGI("Sound level: all=%.4f game=%.4f before=%.4f%s | MOD sounds %u, held %u | settings=%.3f lever=%.2f reads=%d",l.all,l.game,l.before,l.loud?" LOUD":"",
                 soundgate::started.exchange(0),soundgate::held.exchange(0),set,mastervolume::output().gain(),l.reads);
        });
    }).detach();
}
// "Main system: activating combat mode", with the monitor of a cabin that is started from the dark (start_voice.hpp).
void followStartVoice(){
    using Said=startvoice::Player::Said;
    static bool told;
    if(!std::exchange(told,true)) LOGI("Start voice: usable=%d, the game's own can be stopped=%d",startvoice::player().usable(),startvoice::player().stops());
    static unsigned seen;
    const unsigned starts=display?display->coldStarts():0;
    const bool begins=starts>seen && viewmode::cockpit();
    seen=starts;
    const auto s=startvoice::player().frame(GetTickCount64(),{display && display->unlit(),begins,sceneNow.known && sceneNow.loading});
    if(!s.what) return;
    static const char* const words[]{"","the game's own stopped, the cabin is dark","the game's own left, the cabin is up","said now","refused by the engine",
                                     "forgotten, the mission is over","the game's own stopped, it has been said","ended"};
    static unsigned lines=0;
    if(lines++<400) LOGI("Start voice: %s playing=%u ms=%llu",words[s.what],s.playing,s.ms);
}
// Once per Present.
void followBoot(){
    tellSounds();
    followStartVoice();
    static unsigned seen;
    const unsigned starts=display?display->powerUps():0;
    // The game's own view has no starter, and leaving the cabin takes its sound along.
    static bool heard;
    const bool cabin=viewmode::cockpit();
    if(starts>seen && cabin) tellBoot(boot::player().play(GetTickCount64(),boot::kChosen),"starter");
    else if(heard && !cabin) tellBoot(boot::player().play(GetTickCount64(),0),"view");
    heard=cabin;
    seen=starts;
    tellBoot(boot::player().watch(GetTickCount64()),"");
}
// A changed value goes to the launcher's file as well, for the next start.
options::Later settingFile{[](const options::Later::One& o,bool kept){LOGI("%s: setting %d=%d kept=%d",o.pad?"Panel":"Pause menu",o.row,o.value,kept);},settingDefault};
void changeSetting(int row,int on,bool pad=false){
    if(row==options::Cutscenes) cutscenesWanted=on;
    else if(row==options::View) viewmode::want(viewmode::View(on));
    else if(row==options::Light) light::choose(on);
    else if(row==options::Head) ownhead::choose(on!=0);
    else if(const auto w=options::choiceOf(row)) viewchoice::choose(*w,on);
    else if(!display || !display->change(row,on)) return;
    wchar_t file[MAX_PATH]{};
    const auto n=GetEnvironmentVariableW(L"AC6VR_SETTINGS",file,MAX_PATH);
    settingFile.add({n && n<MAX_PATH?file:L"",row,on,pad});     // without a file it is for this session only
}
// The lever of the volume of everything, MUTE and VOL (panel_memory.hpp): as they were left before this start of the game.
panelmemory::Memory panelMemory;
std::wstring settingsPath(){
    wchar_t file[MAX_PATH]{};
    const auto n=GetEnvironmentVariableW(L"AC6VR_SETTINGS",file,MAX_PATH);
    return n && n<MAX_PATH?file:L"";
}
void recallPanel(){
    display->panel(panelmemory::read(settingsPath(),display->panel()));
    const auto p=display->panel();
    panelMemory.begin(p);
    if(p.mute) ac6::lobbyMute()=true;       // one switch with the MUTE of the lobby
    LOGI("Left panel: volume lever=%d MUTE=%d VOL=%d",p.lever,p.mute,p.volume);
}
// Once per Present. `sortie`: mastervolume::Sortie. In the game's own view and on a monitor nobody sees or reaches the lever.
void followPanel(bool sortie,uint64_t now){
    auto& out=mastervolume::output();
    const bool counts=sortie && display && display->hasMaster() && viewmode::cockpit() && !viewmode::desktop();
    static bool usable=true;
    if(silentrun::on()){
        if(silentrun::step(now)) LOGI("Silent run: the output of the sound engine is at 0");
    }else if(out.frame(mastervolume::factor(counts?display->panel().lever:0),now)) LOGI("Master volume: x%.3f sortie=%d",out.gain(),sortie);
    if(usable && !out.usable()){usable=false;LOGW("Master volume: the game has no function for it, or it said no. The lever does nothing");}
    if(!display) return;
    if(viewmode::cockpit() && !silentrun::on()) clicksound::device().want();
    if(display->masterMoved()){
        const int place=display->panel().lever;
        LOGI("Volume lever: %d counts=%d",place,counts);
        if(counts && out.usable()) display->tell(mastervolume::told(place,ac6::coopnative::japanese(ac6::mem::process())));
    }
    static int tenth=-1;
    if(!display->turnsVolume()){
        if(tenth>=0) LOGI("Voice volume: turned to %d",display->panel().volume);
        tenth=-1;
    }else if(const int now_=(display->panel().volume+5)/10;now_!=tenth){
        tenth=now_;
        display->tell(options::toldVolume(tenth,ac6::coopnative::japanese(ac6::mem::process())));
    }
    panelMemory.step(display->panel(),display->turnsVolume(),[](int row,int value){settingFile.add({settingsPath(),row,value,true});});
}
// For the settings program, which follows the language of the game: only once a save has been read, because until then
// the game's memory says Japanese to everybody.
void followLanguage(const mem::Memory& m,uint64_t now){
    static uint64_t looked;
    const auto& s=sceneNow;
    if(now-looked<1000 || !s.known || s.loading || !(s.control || s.paused || s.mission==ac6::start::garage)) return;
    looked=now;
    status.speak(coopnative::japanese(m));
}
// Nobody reaches the switches of the cabin: no VR controller has been seen since the game began, or the gamepad is what is used.
bool withoutHands(){return display && (!display->handsSeen() || padPlays());}
// What the rows of the page of settings show now.
options::Set pauseSettings(bool normal){
    options::Set s;
    if(display) s=display->settings();
    s.there[options::View]=true;
    s.on[options::View]=uint8_t(viewmode::wanted());
    const bool desktop=viewmode::desktop();
    const bool cabin=display && display->hasCabin() && !normal;
    if(!cabin) for(const int row:{options::Body,options::Toggle,options::StickPitch,options::StickTurn,options::Filter,options::Startup}) s.there[size_t(row)]=false;
    if(desktop) s.there[options::Toggle]=s.there[options::StickPitch]=s.there[options::StickTurn]=false;  // no hands
    options::fill(s);
    s.there[options::Head]=cabin;                    // the normal view shows the AC from outside
    for(const auto row:options::kOrder) if(options::choiceOf(row)) s.there[size_t(row)]=cabin && options::madeRow(row);
    if(desktop) s.there[options::PitchLock]=false;    // on the monitor nothing is locked
    s.there[options::StickDetach]=s.there[options::StickDetach] && s.there[options::StickTurn];     // for hands on control sticks
    s.there[options::SenseLeft]=s.there[options::SenseRight]=s.there[options::SenseLeft] && s.there[options::StickTurn];
    s.there[options::Light]=!desktop && (display || testEyes.on());
    s.on[options::Light]=uint8_t(light::level());
    s.there[options::Cutscenes]=cabin && !desktop && options::madeRow(options::Cutscenes);   // on the monitor they are the game's own picture
    s.on[options::Cutscenes]=cutscenesWanted;
    s.there[options::Voice]=s.there[options::Mute]=s.there[options::Volume]=display && (normal || desktop || withoutHands());  // nobody reaches the switch, the button and the knob
    s.grey[options::Voice]=s.grey[options::Mute]=s.grey[options::Volume]=!coopNow.room || coopNow.others.empty();
    return s;
}
// One of the nine buttons at the right was pressed (options::kPad, the last puts the eight back). Gives the two lines for the
// instrument panel; nothing where the button does nothing.
[[maybe_unused]] options::Told pressPad(int button,bool ja){
    const auto now=pauseSettings(!viewmode::cockpit());
    const auto can=[&](int row){return now.there[size_t(row)] && !now.grey[size_t(row)];};
    if(button==options::kPadReset){
        for(const int row:options::kPad) if(can(row) && options::changed(now,row)) changeSetting(row,options::first(row),true);
        return options::toldReset(ja);
    }
    const bool above=button==options::kPadTag || button==options::kPadDetach;
    if(!above && (button<0 || button>=int(options::kPad.size()))) return {};
    const int row=button==options::kPadTag?options::AllyTag:button==options::kPadDetach?options::StickDetach:options::kPad[size_t(button)];
    if(!can(row)) return {};
    const int next=options::following(row,now.on[size_t(row)]);
    changeSetting(row,next,true);
    if(row==options::StickDetach) return {};        // it says itself what is to be done now (Cockpit::sayDetach)
    return options::told(row,next,ja);
}
// Whether the title's own list stands, and nothing over it: there the lobby can be opened. What stands goes to the log, numbers only.
bool titleList(const mem::Memory& m){
    if(!atTitle || !lobbyRows) return false;
    const auto open=ac6::cooptitle::windows(m);
    static std::vector<ac6::cooptitle::Window> was;
    static unsigned lines=0;
    if(open!=was && lines<60){
        ++lines;
        std::string all;
        for(const auto& w:open){
            char one[64]{};
            std::snprintf(one,sizeof one," %X rows=%d at=%d",w.type,w.rows,w.selected);
            all+=one;
            for(int i=0;i<w.rows && i<int(w.captions.size());++i) all+=(i?",":" ")+std::to_string(w.captions[size_t(i)]);
        }
        LOGI("Garage COOP title: windows=%zu%s",open.size(),all.c_str());
    }
    was=open;
    return ac6::cooptitle::own(open);
}
// The lobby on a page of its own: over the title's list, and behind COOP in the pause menu of the first mission. True: it stands.
bool followLobbyPage(const mem::Memory& m,uint64_t now,bool pause,bool asked,bool ja,unsigned held){
    static ac6::cooptitle::Entry entry;
    const bool list=titleList(m) && !coopPage.takes();
    const int pad=padHeld();
    const bool pressed=entry.step(list,(pad>=0 && pad&XINPUT_GAMEPAD_Y) || (background::focused(nullptr) && menuinput::key(DIK_C,now)),now);
    if(!lobbyRows) return false;
    auto& desk=lobbyRows->desk();
    if((pressed || asked) && !coopPage.open()){
        coopPage.open(desk.view());
        LOGI("Garage COOP: the lobby's page opened %s",asked?"in the pause menu":"at the title");
    }
    const bool stood=coopPage.open();
    if(coopPage.step(desk,{now,pause || (atTitle && ac6::cooptitle::own(ac6::cooptitle::windows(m))),held,ja}) && pause) pauseMenu.open(pausemenu::Screen::menu,pausemenu::Coop);
    if(stood && !coopPage.open()) LOGI("Garage COOP: the lobby's page closed");
    pauseFace.title=list && entry.stands(now);
    return coopPage.open();
}
// The rows of this MOD in the pause menu, and the pages behind them. Gives the report to start.
pausemenu::Menu::Out followPause(const mem::Memory& m,uint64_t now,bool paused,bool page,bool ja){
    static pauserows::Rows::Status told;
    static bool counted;
    const auto& s=sceneNow;
    const bool saved=s.known && !s.loading && (s.control || s.paused || s.mission==ac6::start::garage);
    // The hook takes a moment, so it has a thread of its own, before the first pause.
    static bool keys;
    if((saved || atTitle) && !keys){
        keys=true;
        std::thread([]{LOGI("Pause menu: keyboard=%d",menuinput::hook());}).detach();
    }
    const auto system=told.menus && s.known && !s.loading?pauserows::system(m):std::nullopt;      // SYSTEM, of the garage or of a pause (214)
    const auto state=saved || told.menus?pauseRows.tick(m,now,ja,!paused && !system):told;
    if(!(state==told)){
        told=state;
        LOGI("Pause menu: rows=%s menus=%d texts=%d system=%d",state.state==pauserows::Rows::State::placed?"placed":state.state==pauserows::Rows::State::refused?"refused":"waiting",state.menus,state.texts,state.system);
    }
    pauserows::Seen seen;
    const auto open=page?coopnative::lists(m):std::vector<coopnative::List>{};
    if(open.size()==1) seen=pauserows::look(m,open[0]);
    const bool ours=pauseRows.watch(m,open.size()==1?open[0]:coopnative::List{},seen,now);  // no list as well: what was wrong is over
    if(ours!=counted){
        counted=ours;
        LOGI("Pause menu: list rows=%d ours=%d right=%d counted=%d",seen.rows,seen.ours,seen.right,ours);
    }
    const bool inSystem=pauseRows.watch(m,system,now);
    static int systemTold=0;
    if(const int is=system?1+(system->row>=0)+2*system->right+4*inSystem:0;std::exchange(systemTold,is)!=is && system)
        LOGI("Pause menu: SYSTEM rows=%d ours=%d right=%d counted=%d paused=%d mission=%d window=%llx row=%llx",system->list.rows,system->row,system->right,inSystem,paused,s.mission,
             (unsigned long long)system->type,(unsigned long long)system->decide);
    const bool stands=seen.pause || inSystem;
    if(!paused && !inSystem) pauseMenu.resumed();
    if(const auto row=pauseRows.take();row && (ours || inSystem) && !pauseMenu.takes()){
        pauseMenu.open(*row==pauserows::Row::Menu?pausemenu::Screen::menu:pausemenu::Screen::guide);
        LOGI("Pause menu: %s opened",*row==pauserows::Row::Menu?"VR MENU":"the guide");
    }
    const bool normal=!viewmode::cockpit();
    pausemenu::Menu::In in{now,stands,menuinput::held(now),{},ja,normal,reportTake.busy() || reportRecord || reportFiling.busy()};
    static auto by=pausemenu::By::pad;
    in.by=by=pausemenu::by(menuinput::state().pad.load(),menuinput::state().keys.load(),controllers::padForButtons().load(),by);
    in.hands=display && !withoutHands() && !viewmode::desktop();
    static int handsTold=-1;
    if(stands && std::exchange(handsTold,int(in.hands))!=int(in.hands)) LOGI("Pause menu: hands seen=%d",in.hands);
    if(stands) in.set=pauseSettings(normal);
    static int pitchTold=-1;
    if(const int there=in.set.there[options::PitchLock];stands && std::exchange(pitchTold,there)!=there) LOGI("Pause menu: pitch lock row=%d value=%d",there,int(in.set.on[options::PitchLock]));
    in.coop=lobbyRows && s.mission==ac6::coopsortie::kFirstMission;
    const auto out=pauseMenu.step(in);
    if(out.row>=0) changeSetting(out.row,options::following(out.row,in.set.on[size_t(out.row)],out.up));
    pauseFace=pauseMenu.shown();
    const bool lobby=followLobbyPage(m,now,seen.pause,out.coop,ja,in.held);
    bool updateTakes=false;
    if(pauseFace.title){
        pauseFace.opens=ac6::padnames::opens(by==pausemenu::By::keys,padPlays(),by==pausemenu::By::wand,ac6::padnames::leftIsB());
        static int told=-1;
        static unsigned lines;
        if(const int o=int(pauseFace.opens);std::exchange(told,o)!=o && lines++<50) LOGI("Garage COOP: the title's line names control %d (0 Y, 1 the left B, 2 the right trackpad, 3 the C key)",o);
    }
    if(lobby || pauseFace.title){
        pauseFace.japanese=ja;
        pauseFace.normal=normal;
        pauseFace.by=by;
    }
    if(lobby){
        pauseFace.screen=pausemenu::Screen::coop;
        pauseFace.lobby=coopPage.face();
        return out;
    }
    if(stands && !pauseMenu.open()){
        pauseFace.coop=in.coop;
        pauseFace.soon=true;
        pauseFace.japanese=ja;
        pauseFace.normal=normal;
        pauseFace.by=by;
        pauseFace.set=in.set;
        if(ja && seen.right) pauseFace.name=seen.rows-1;
        if(!normal && !viewmode::desktop()) pauseFace.list=seen.rows;
    }
    // Only the top garage menu, never a sortie, loading screen, lobby panel or cutscene.
    if(status.values && !scripted()) {
        static garageupdate::Prompt update;
        auto* p=status.values;
        const bool here=lobbyShown.top && s.known && !s.loading && !s.cut && s.mission==ac6::start::garage &&
                        !lobby && !stands && pauseFace.screen==pausemenu::Screen::closed;
        const bool room=lobbyRows && (lobbyRows->desk().view().in() || lobbyRows->desk().view().busy());
        const int held=padHeld();
        const bool front=here && background::focused(nullptr);
        const int state=InterlockedCompareExchange(p+6,0,0);
        unsigned keys=in.held;
        if(front) {
            if(menuinput::key(DIK_Y,now)) keys|=64;
            if(menuinput::key(DIK_N,now)) keys|=128;
            if((held>=0 && (held&XINPUT_GAMEPAD_X)) || (GetAsyncKeyState(VK_F9)&0x8000)) keys|=256;
        }
        const auto frame=update.step(now,here,lobbyShown.update,!lobbyShown.extra,room,front,keys,state,InterlockedCompareExchange(p+7,0,0));
        updateTakes=frame.take;
        if(frame.request) InterlockedExchange(p+5,frame.request);
        pauseFace.update=frame.notice;
        if(frame.notice.state) {
            pauseFace.japanese=ja;
            pauseFace.update.device=padnames::opens(false,padPlays(),by==pausemenu::By::wand,padnames::leftIsB());
        }
    }
    menuinput::take(pauseMenu.takes() || coopPage.takes() || updateTakes);
    return out;
}
// The window with two answers in the middle of a mission.
void followQuestion(){
    static std::optional<bool> logged;
    static ac6::choice::Stands stands;
    const bool up=ac6::choice::asked(ac6::mem::process());
    static unsigned lines{};
    if(up!=logged && (up || logged) && lines<200){++lines;LOGI("The mission asks for an answer=%d",up);}
    logged=up;
    display->question(stands.step(up,sceneNow));
}
// AC6VR_TEST_CHOICE="MS,LEFT,RIGHT,TIMES", background test runs only: that window in any sortie (choice_test.hpp).
void trialQuestion(){
    static const bool wanted=[]{
        wchar_t text[64]{};
        const auto n=background::active()?GetEnvironmentVariableW(L"AC6VR_TEST_CHOICE",text,64):0;
        if(!n || n>=64) return false;
        char plain[64]{};
        for(DWORD i=0;i<n;++i) plain[i]=text[i]<128?char(text[i]):'?';
        using Tester=ac6::choice::Tester;
        const auto plan=Tester::Plan::parse(plain);
        static Tester::Open open=nullptr;
        open=plan?Tester::gameOpen(ac6::mem::process()):nullptr;
        LOGI("Test question: plan=%d window=%d",plan.has_value(),open!=nullptr);
        if(!open || !ac6::attachCoopAir()) return false;
        static Tester tester(*plan);
        ac6::coopairdetail::choiceTest=+[]{
            const auto e=tester.step(ac6::mem::process(),GetTickCount64(),[](int32_t kind){open(nullptr,kind);});
            if(e.opened) LOGI("Test question %u up",e.number);
            if(e.answered) LOGI("Test question %u answered=%d",e.number,e.answer);
        };
        return true;
    }();
    (void)wanted;
}
// The right stick of the cabin says for itself which way is up. The game's own option must not turn that round.
void followLook(){
    static const bool known=ac6::mem::supported(ac6::mem::process());
    if(!known) return;
    static std::optional<ac6::lookoption::Reversed> logged;
    const auto now=ac6::lookoption::read(ac6::mem::process());
    if(now && now!=logged) LOGI("Camera option of the game: up/down %s, left/right %s",now->upDown?"reverse":"normal",
                                now->leftRight?"reverse":"normal");
    if(now) logged=now;
    display->lookReversed(now && now->upDown);
}
// The thumbstick on the right lever: to the left the aim goes to the horizon (99, 129), by its own angle, or with the pad's right
// stick, up and down; only until it is level, and the lever's own word stops it. To the right the view goes to its place in the
// seat (135), also with the hand off that lever (158). AC6VR_AIM_LEVEL_STICK=1: with the stick alone, for a comparison.
void levelAim(std::optional<XINPUT_GAMEPAD>& pad){
    static const bool known=ac6::mem::supported(ac6::mem::process());
    static ac6::aimlevel::Level level;
    static const bool said=(LOGI("Aim level: right thumbstick on=%d",known),true);
    static unsigned lines=0;
    (void)said;
    const auto hand=pad?display->levelHand():std::nullopt;
    const auto us=uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    if(!known) return;
    const auto up=hand?ac6::aimlevel::elevation(ac6::mem::process()):std::nullopt;
    const double now=double(us)*1e-6;
    static const bool stickAlone=[]{
        wchar_t option[2]{};
        return GetEnvironmentVariableW(L"AC6VR_AIM_LEVEL_STICK",option,2)==1 && option[0]==L'1';
    }();
    if(const auto value=level.step(now,hand,up,stickAlone?nullptr:&ac6::aimlevel::turn()); value && pad)
        pad->sThumbRY=SHORT(std::lround((display->lookTurned()?-*value:*value)*32767));
    if(const auto end=level.ended(); end!=ac6::aimlevel::End::none && lines<200){
        ++lines;
        LOGI("Aim level: %.1f to %.1f degrees in %.2f s (%s, by the %s, full tilt %.0f deg/s)",double(level.start()/ac6::aimlevel::kDegree),
             double(up.value_or(0)/ac6::aimlevel::kDegree),level.seconds(),ac6::aimlevel::name(end),level.byStick()?"stick":"angle",
             double(level.fullTilt()/ac6::aimlevel::kDegree));
    }
}
// The mouse on the desk, for the pilot in the headset (mouse_rest.hpp). `pad`: of the hands.
void deskMouse(const std::optional<XINPUT_GAMEPAD>& pad){
    static mouserest::Rule rule;
    static mouserest::Keep was{};
    static unsigned lines=0;
    const auto used=[](const XINPUT_GAMEPAD& p){
        const auto over=[](SHORT v){return v>8000 || v<-8000;};
        return p.wButtons || p.bLeftTrigger>30 || p.bRightTrigger>30 || over(p.sThumbLX) || over(p.sThumbLY) || over(p.sThumbRX) || over(p.sThumbRY);
    };
    const auto now=GetTickCount64();
    const auto focus=display->focused();
    const auto whole=padSeen();
    mouserest::Rule::In in;
    in.now=now;
    in.counts=mouserest::said().counts.exchange(0,std::memory_order_relaxed);
    in.cabin=focus && viewmode::cockpit() && !viewmode::desktop() && sceneNow.known && !sceneNow.loading && !sceneNow.paused &&
             sceneNow.control && !sceneNow.cut && !display->menuOpen() && !display->questioned() && !pauseMenu.takes();
    in.focus=focus.value_or(false);
    in.hands=(pad && used(*pad)) || (whole && used(*whole));
    in.held=display->leverHeld();
    in.keys=used(desktop::keyPad(desktop::keyTable(),[now](int key,int){return menuinput::key(key,now);}));
    const auto keep=rule.step(in);
    mouserest::say(keep,now);
    if(std::exchange(was,keep)!=keep && lines<400){
        ++lines;
        LOGI("Desk mouse: %s (session in front=%d)",keep==mouserest::Keep::all?"nothing of it for the game":keep==mouserest::Keep::ways?"does not turn the AC":"the game's",int(in.focus));
    }
}
// After followScene(), once per Present.
void followReport(){
    followBoot();
    const auto now=GetTickCount64();
    const auto& m=mem::process();
    followLanguage(m,now);
    const bool paused=sceneNow.known && sceneNow.paused;
    const bool page=paused && report::firstPage(m),ja=coopnative::japanese(m);
    const auto step=followPause(m,now,paused,page,ja);
    if(step.record){
        if(!reportRecord) reportRecord=std::make_unique<hmdrecord::Recorder>();
        const bool open=reportRecord->start(folder,kRecordColumns,L"report") && reportFiling.begin(reportRecord->directory(),ja);
        unsigned before=0;
        if(open){
            (void)report::names(reportRecord->directory(),report::players().list());
            reportRows.give(*reportRecord);
            before=reportRing.press();
            reportTake.start(now);
        }
        LOGI("Problem recorded by the player: files=%d pictures before=%u memory=%.0f MB taken=%u left out=%u tick=%llu",
             open,before,double(reportRing.bytes())/1e6,reportRing.taken,reportRing.left,now);
    }
    reportPictures=reportTake.step(now,paused);
    static const wchar_t keeps=[]{
        wchar_t option[2]{};
        return GetEnvironmentVariableW(L"AC6VR_REPORT_RING",option,2)==1?option[0]:L'0';
    }();
    using Mode=report::Ring::Mode;
    reportRolls=!reportTake.busy() && sceneNow.known && !paused && !sceneNow.loading;
    const bool with=keeps==L'1' || (keeps==L'2' && now/10000%2);
    if(keeps==L'2'){
        static bool was;
        framecost::variant=with;
        if(std::exchange(was,with)!=with) LOGI("Report ring on=%d memory=%.0f MB taken=%u left out=%u",with,double(reportRing.bytes())/1e6,reportRing.taken,reportRing.left);
    }
    reportRing.mode=reportTake.busy()?reportPictures?Mode::after:Mode::rest:reportRolls && with?Mode::roll:Mode::rest;
    if(reportRecord){
        reportRing.hand(*reportRecord,primary);
        if(!reportTake.busy() && reportRing.empty() && reportRecord->settled()){
            const bool filed=reportRecord->active();
            (void)report::names(reportRecord->directory(),report::players().list());
            reportRecord->close();
            reportRecord.reset();
            if(filed) reportFiling.complete(now);
            if(keeps==L'0') reportRing.release();        // its memory was for this report alone
        }
    }
    reportFiling.step(now);
    using Line=report::Face::Line;
    report::Face line;
    line.line=reportTake.resumed()?Line::recording:reportTake.busy()?Line::none:reportRecord?Line::making:reportFiling.state();
    if(line.line!=Line::none){
        line.left=line.line==Line::recording?reportTake.left():0;
        if(line.line==Line::saved) line.name=reportFiling.name();
        line.japanese=paused?ja:reportFiling.ja();
    }
    if(display) display->pages(pauseFace,line);
    testEyes.pauseFace=pauseFace;
    testEyes.reportFace=line;
    testEyes.reportRing=&reportRing;
}
void reportState(const Observed& obs,int stage,bool armed,bool sent,bool flat,bool cinema,const XINPUT_GAMEPAD* pad){
    const auto now=GetTickCount64();
    if(reportRecord) (void)reportRecord->frame(now);
    if(!reportPace.due(now) || !(reportRolls || reportRing.mode==report::Ring::Mode::after)) return;
    auto line=stateColumns(reportPace,obs,stage,armed,sent,flat,cinema,pad);
    if(reportRolls) reportRows.push(now,std::move(line));
    else if(reportRecord){
        if(picturePair) reportRecord->eyes(now,picturePair->eye[0].view,picturePair->eye[1].view);
        reportRecord->row(now,line);
    }
}
// The second eye takes over the frame's shadow maps (shadow_keep.hpp).
void keepShadows(){
    // AC6VR_PRESENT_CORE=1: this thread gets a core of its own (present_core.hpp, off). 1a: three seconds with and three without.
    static const light::Own ownCore=light::own(L"AC6VR_PRESENT_CORE",1);
    if(ownCore.value>0){
        static presentcore::Keeper core;
        if(core.step(!(ownCore.turns && GetTickCount64()/3000%2)))
            if(static bool said=false;!std::exchange(said,true)) LOGI("Present core: %zu of %zu CPUs for the presenting thread",core.cores().own.size(),core.cores().own.size()+core.cores().others.size());
        if(ownCore.turns) framecost::variant=core.active();
    }
    // AC6VR_SHADOW_FIT=1a: the times are kept apart for the seconds with and without it.
    if(shadowfit::requested()==2) framecost::variant=!shadowfit::resting(2,GetTickCount64());
    if(flareonce::requested()){   // the lens flares' fade as well (flare_once.hpp)
        const bool flare=flareonce::frame(GetTickCount64());
        if(flareonce::own().turns) framecost::variant=flare;
    }
    if(!shadowkeep::requested()) return;
    const bool use=shadowkeep::wanted() && !shadowkeep::resting(GetTickCount64());
    if(shadowkeep::requested()==2) framecost::variant=use;
    if(!shadowkeep::maps.frame(use)) return;
    const auto [kept,twice]=shadowkeep::maps.count();
    LOGI("Shadow maps: %d drawn once for both eyes, %d drawn twice",kept,twice);
}
// Fewer pixel shader calls where the eyes do not look (unseen_rate.hpp), for the frames that begin now.
void coarseUnseen(const Dx12Frame& f){
    narrow::width.store(f.width,std::memory_order_relaxed);
    if(!unseen::requested() || viewmode::desktop()){unseen::rates.off();return;} // no lens in front of a monitor
    if(!presented || unseen::resting(GetTickCount64())){framecost::variant=0;unseen::rates.off();return;}
    const auto drawnNow=narrow::wanted.load(std::memory_order_relaxed);
    static narrow::View drawnLast{};
    static int settles=0;                                                       // which picture the change is in is not known here
    if(!(drawnNow==drawnLast)){drawnLast=drawnNow;settles=4;}
    // A cutscene is seen through its opening, and that stands still in the picture (cinema_view.hpp). The headset's own picture is drawn in full there.
    const bool cut=cinemaview::wanted.load(std::memory_order_relaxed);
    if(static bool cutLast=false;std::exchange(cutLast,cut)!=cut) settles=4;
    if(settles || (presented->opening>0)!=cut){settles=std::max(settles-1,0);unseen::rates.off();return;}
    const unseen::Size window=drawnNow.columns?unseen::Size{f.width*drawnNow.columns/narrow::kSteps,f.height*drawnNow.rows/narrow::kRows}:unseen::Size{};
    const bool on=unseen::rates.view([](ID3D12CommandQueue* q,UINT n,ID3D12CommandList* const* lists){q->ExecuteCommandLists(n,lists);},
        f.device,f.queue,cut?cinemaview::seen(*presented):narrow::drawn(*presented,0,drawnNow),cut?cinemaview::seen(*presented):narrow::drawn(*presented,1,drawnNow),{f.width,f.height},
        display && !cut?display->lenses(*presented):unseen::Rates::Lenses{},window);
    framecost::variant=on;
    static int said=-1;
    const int now=on?1+light::level():0;
    if(said==now) return;
    said=now;
    if(on) LOGI("Unseen parts of the picture: 4x4 pixels at a time, in full %.0f%% left, %.0f%% right; for the headset %.0f%%, %.0f%%",
                100.*unseen::rates.fine(0),100.*unseen::rates.fine(1),100.*unseen::rates.fine(0,true),100.*unseen::rates.fine(1,true));
    else LOGW("Unseen parts of the picture: no variable rate shading here, everything in full");
}
// What the player's level leaves out (light_level.hpp), for the frames that begin now.
void lighter(const Dx12Frame& f){
    light::step(GetTickCount64());
    coarseUnseen(f);
    keepShadows();
    const int level=light::level();
    if(light::atStart().turns) framecost::variant=level;
    if(narrow::takesTurns() && presented) framecost::variant=narrow::wanted.load(std::memory_order_relaxed).columns>0;
#if __has_include("smaa.hpp")
    if(quality::edge::byHand()) smaa::on.store(quality::edge::chosen().load(std::memory_order_relaxed)==quality::edge::kOurs);
#endif
    if(!quality::sets().empty()){
        const int set=quality::current.load(std::memory_order_acquire);
        if(quality::takesTurns()) framecost::variant=set;
        static int told=-1;
        if(set!=told) LOGI("Game quality: turn=%u set=%d %s, items %04x, distances of %d kinds",quality::turn.load(std::memory_order_relaxed),set,set?quality::sets()[size_t(set)-1].name.c_str():"as the game has it",quality::written.load(std::memory_order_relaxed),quality::kinds.load(std::memory_order_relaxed));
        told=set;
    }
    static int said=-1;
    if(said<0 || (said!=level && !light::atStart().turns)) LOGI("Light: level=%d turns=%d",level,light::atStart().turns);
    said=level;
}
// The first connection of this run, now or when a headset answers later. The cabin is loaded with it.
relink::End openHeadset(const Dx12Frame& f,relink::Link found={}){
    auto xr=std::make_unique<Display>();
    if(!xr->open(f,useHud,simulated.cabin,found))
        return xr->ended()==relink::End::lost?relink::End::absent:relink::End::broken;
    display=xr.release();
    display->radio().set(!ac6::ownVoice().now().muted);
    recallPanel();
    if(hmdrecord::Recorder::requested()) sessionRecord.start(folder,kRecordColumns);
    display->imageSink={nullptr,[](void*,ID3D12CommandQueue* queue,ID3D12Resource* image,int which,XrTime time) noexcept {
        using hmdrecord::Shot;
        const auto shot=which==0?Shot::left:which==1?Shot::right:which==2?Shot::hud:Shot::menu;
        const auto now=GetTickCount64();
        sessionRecord.image(queue,image,D3D12_RESOURCE_STATE_RENDER_TARGET,shot,now,time);
        reportRing.see(queue,image,D3D12_RESOURCE_STATE_RENDER_TARGET,shot,now,time);
    }};
    return relink::End::none;
}
// Once a frame, before anything asks the display. AC6VR_RELINK=0: a broken connection stays broken, as until 41s.
void keepHeadset(const Dx12Frame& f){
    static const bool wanted=[]{
        wchar_t option[2]{};
        return GetEnvironmentVariableW(L"AC6VR_RELINK",option,2)!=1 || option[0]!=L'0';
    }();
    if(!wanted) return;
    const bool permit=(display && !display->failed()) || missionEnabled();
    switch(keeper.tend(display,f,Display::wantsClock(),GetTickCount64(),permit,
                       [&](relink::Link found){return openHeadset(f,found);})){
    case relink::Keeper::Now::away: publishPad(nullptr);status.set(5);break;
    case relink::Keeper::Now::back: status.set(1);break;
    case relink::Keeper::Now::fine: case relink::Keeper::Now::broken: break;
    }
}
// Where the game's compass is seen in this frame, for the friends on it (marker_compass.hpp).
std::optional<markercompass::Plane> compassPlane(const Pair& pair){
    if(!display->compassSeen()) return {};
    if(!viewmode::desktop()) return markercompass::onBoard(pair);
    const auto& e=pair.eye[0];
    const auto p=desktop::pins(false,(e.r-e.l)/(e.u-e.d));
    return p.count?markercompass::onWindow(pair,p.part[p.count-1],p.lift):std::nullopt;
}
// The game's window beside the headset: what one eye sees, or the view from between them (window_mirror.hpp). Without it the window holds the bare
// picture that the second eye was made from. Before the runtime gets its images back.
void showWindow(const Dx12Frame& f,const Pair* pair,bool stereo){
    static auto& window=*new mirror::Window;  // never taken down: the game's device goes first
    const mirror::Window::Target to{f.device,f.queue,f.backBuffer,f.format};
    if(viewmode::desktop()){
        // Not a second picture but the one: the eye was drawn for this window.
        if(!stereo || display->failed()){window.forget();window.prepare(to);return;}
        const framecost::Scope cost{framecost::Gpu::window};
        const auto shown=pair?display->shown(*pair,0):std::nullopt;
        const bool whole=display->hudWhole();
        const float aspect=float(f.width)/f.height;
        // What the HUD shows only at times has a place of its own as long as it is there (desktop_hud.hpp).
        static const bool known=desktop::hudKnown(mem::process());
        static desktop::Lingers lingers;
        static desktop::OnHud told;
        const auto on=lingers.at(known?desktop::onHud(mem::process()):desktop::OnHud{},GetTickCount64());
        if(!(on==told)){
            told=on;
            LOGI("Desktop HUD: speech=%d time=%d boss=%d",on.speech,on.time,on.boss);
        }
        if(!shown || !window.draw(to,{shown->eye,shown->panel,shown->format},desktop::eyeGrid(),desktop::hudGrid(whole,aspect,pair->gameFov),
                                  desktop::pins(whole,aspect,on))) window.again(to);
        return;
    }
    const auto choice=mirror::chosen();
    const bool wanted=choice.shown(GetTickCount64());
    if(choice.kind==mirror::Choice::Kind::turns) framecost::variant=wanted;
    if(!stereo || !wanted || display->failed()){
        window.forget();
        if(choice.kind!=mirror::Choice::Kind::off) window.prepare(to,choice.between());
        return;
    }
    const framecost::Scope cost{framecost::Gpu::window};
    const bool centre=choice.between() && !window.oneEyeOnly();
    const int one=choice.between()?0:choice.eye;
    const auto shown=pair?display->shown(*pair,one):std::nullopt;
    const auto other=shown && centre?display->shown(*pair,1):std::nullopt;
    if(!shown || (centre && !other)){window.again(to);return;}
    const auto eye=centre?mirror::between(*pair,float(f.width)/f.height):pair->eye[one];
    const bool deep=centre && shown->depth && other->depth;
    const bool drawn=centre?window.drawBetween(to,{{shown->eye,other->eye},{shown->depth,other->depth},shown->panel,shown->format},*pair,eye,shown->pose,shown->size):
                            window.drawEye(to,{shown->eye,shown->panel,shown->format},eye,shown->pose,shown->size);
    static int said=-1;
    static uint64_t saidAt{};
    const auto now=GetTickCount64();
    const int state=int(drawn)|int(centre)<<1|int(deep)<<2;
    if(said==state || (saidAt && now-saidAt<1000)) return;
    said=state;
    saidAt=now;
    const auto box=mirror::fit(LONG(f.width),LONG(f.height),mirror::eyeAspect(eye));
    LOGI("Window mirror: %s drawn=%d %.1f left, %.1f right, %.1f up, %.1f down, full %ldx%ld in %ux%u",
         centre?deep?"between the eyes, cabin by its depth":"between the eyes, no cabin":one?"right eye":"left eye",int(drawn),
         57.2958*std::atan(-eye.l),57.2958*std::atan(eye.r),57.2958*std::atan(eye.u),57.2958*std::atan(-eye.d),
         box.right-box.left,box.bottom-box.top,f.width,f.height);
}
// The friends on the game's compass, in its own picture on the monitor (marker_plain.hpp). Who is alone has that picture as it is.
void plainFriends(const Dx12Frame& f,const Observed& obs,bool play){
    static auto& marks=*new ac6::plainmarks::Friends;   // never taken down: the game's device goes first
    const auto& m=mem::process();
    marks.draw({f.device,f.queue,f.backBuffer},ac6::friendtags::board().all(),sceneNow,play && !obs.eyeWritten,
               obs.reads && obs.fov>0?&obs.base:nullptr,pictureLine.ahead(),GetTickCount64(),
               [&]{const auto p=mem::physicsPose(m,mem::localPlayer(m));return p?std::optional(p->position):std::nullopt;},
               [&](const ac6::friendtags::Tag& t){return ac6::friendtags::foot(m,t);});
    if(*marks.news()) LOGI("%s",marks.news());
    if(!*marks.news(true)) return;
    LOGI("%s",marks.news(true));
    // Onto the disk before the picture goes to the GPU: also a PC that has to be switched off then keeps the line. Twice in a session.
    const HANDLE log=CreateFileW((folder+L"AC6VR.log").c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
    if(log==INVALID_HANDLE_VALUE) return;
    FlushFileBuffers(log);
    CloseHandle(log);
}
// Is the mission's world being taken down? Asked at each present, and again right before the right eye: the game goes on meanwhile.
bool worldGoes(bool again){
    const auto& m=mem::process();
    const bool before=mapStep.down(),map=!mock && sceneNow.known && mapStep.ask(m);
    if(map && !before)
        LOGI("World: the map goes, step %d>%d at=%llu, both eyes: last picture %d, this one 0%s",mapStep.last.now,mapStep.last.next,
             static_cast<unsigned long long>(GetTickCount64()),int(secondEye),again?" (asked again)":"");
    const bool goes=ac6::worldends::leaves(mock,sceneNow.known,sceneNow.loading,mem::localPlayer(m)!=0,map);
    worldLeaves=goes;
    ac6::Layers::leaving=goes;
    return goes;
}
void present(api::command_queue* q,api::swapchain* sc,const api::rect*,const api::rect*,
             uint32_t,const api::rect*){
    auto d=sc->get_device();
    if(inPresent || d->get_api()!=api::device_api::d3d12) return;
    framecost::cpu(framecost::Cpu::game);
    ac6::viewmode::trial(GetTickCount64());
    if(ac6::viewmode::present(std::exchange(pairShown,false),GetTickCount64()))
        LOGI("View changed: %s, turn %u at=%llu",ac6::viewmode::cockpit()?"the cockpit":"the game's own",ac6::viewmode::turns(),GetTickCount64());
    if(stall::on()) stall::recorder().present([](const char* line){LOGI("Stall: %s",line);});
    if(const auto r=ac6::arms::report(GetTickCount64())) LOGI("Arm trace: %s",r->data());
    if(const auto r=ac6::strafe::report(GetTickCount64()))
        LOGI("Aim-facing movement: %s",ac6::strafe::text(*r).data());
    readVitals();
    readOwnVoice();
    placeCoopRow(static_cast<HWND>(sc->get_hwnd()));
    publishPlanPad();
    Dx12Frame f;
    f.device=reinterpret_cast<ID3D12Device*>(d->get_native());
    f.queue=reinterpret_cast<ID3D12CommandQueue*>(q->get_native());
    auto back=sc->get_current_back_buffer();
    f.backBuffer=reinterpret_cast<ID3D12Resource*>(back.handle);
    if(primary && f.queue && primary!=f.queue) return;
    if(!f.device || !f.queue || !f.backBuffer){
        if(display && !mock) ac6::openMarkerWindow(ac6::markerSources,0);
        return;
    }
    auto desc=d->get_resource_desc(back);
    f.width=desc.texture.width;
    f.height=desc.texture.height;
    f.format=DXGI_FORMAT(desc.texture.format);
    if(!f.width || !f.height){
        if(display && !mock) ac6::openMarkerWindow(ac6::markerSources,0);
        return;
    }
    primary=f.queue;
    // The headset's picture is decoded as SDR (dx12_blit.cpp): the settings app reads this line and asks for HDR to be turned off.
    static int spaceTold=-1;
    if(const auto space=sc->get_color_space();int(space)!=spaceTold){
        spaceTold=int(space);
        LOGI("Picture: colour space %d%s",spaceTold,space==api::color_space::hdr10_pq || space==api::color_space::extended_srgb_linear?", HDR":"");
    }
    drawLobby(f,sc->get_color_space());
    if(traceCore){
        LARGE_INTEGER presentTime{};
        if(acTest || garageHudMode==garagehud::Mode::Dual) QueryPerformanceCounter(&presentTime);
        if(acTestOperation){
            if(seatCalibration && operationRecord.start)
                actest::cost::trace.begin(presentTime.QuadPart,GetTickCount64()-operationRecord.start);
            passes::hudtrace::contribution::service(coreFolder,garageDisplay.cancelled.load());
            actest::cost::trace.mark(actest::cost::DeltaService);
            archiveCalibrationLayer();
        }
        if(garageDisplay.cancelled.load()){
            if(garageHudMode==garagehud::Mode::Dual) garageDual.stop(sc);
            if(acTestOperation) passes::hudtrace::stop();
            if(!coreGarage) return;
            if(acTestManual){stopManual();return;}
            if(acTestOperation){operationRecord.close();stopViewTiming();seatProbe.flush();}
            if(acTest) cancelAcTest();
            static bool closing=false;
            if(!closing){
                if(garageReady) garageReady(FALSE);
                auto hwnd=static_cast<HWND>(sc->get_hwnd());
                DWORD owner=0;
                GetWindowThreadProcessId(hwnd,&owner);
                if(owner==GetCurrentProcessId()) closing=PostMessageW(hwnd,WM_CLOSE,0,0)!=FALSE;
            }
            return;
        }
        static ULONGLONG start=GetTickCount64(),seen{};
        static bool closing=false;
        if(!attempted){
            attempted=true;
            SYSTEMTIME t{};
            GetLocalTime(&t);
            wchar_t name[96]{};
            swprintf_s(name,L"%ls-%04u%02u%02u-%02u%02u%02u-%lu",acTest?L"ac-test":L"core",t.wYear,t.wMonth,t.wDay,
                t.wHour,t.wMinute,t.wSecond,GetCurrentProcessId());
            auto path=folder+name;
            if(CreateDirectoryW(path.c_str(),nullptr)){
                coreFolder=path+L"\\";
                if(acTest) LOGI("AC TEST directory created: %ls",name);
            }
            else LOGE("Core trace directory unavailable");
            if(coreGarage && !coreFolder.empty()){
                if(auto boot=GetModuleHandleW(L"AC6VRBoot.dll")){
                    garageReady=reinterpret_cast<GarageReady>(GetProcAddress(boot,"GarageReady"));
                    if(acTestManual) manualConnect=reinterpret_cast<menu::Connect>(
                        GetProcAddress(boot,"GarageManualMenu"));
                    if(coreInspect && !acTestManual) inspection.send=reinterpret_cast<inspect::Step>(
                        GetProcAddress(boot,"GarageInspectStep"));
                    wchar_t flag[32]{};
                    auto length=GetEnvironmentVariableW(L"AC6VR_TEST_STRAFE_AD",flag,32);
                    if(acTestOperation && length && length<32 &&
                       (!wcscmp(flag,L"LEFT_RIGHT_ONLY") || !wcscmp(flag,L"PROBE_DEFAULT")) &&
                       GetEnvironmentVariableW(L"AC6VR_TEST_MOVING_SEAT",flag,32)==1 && flag[0]==L'1' &&
                       !GetEnvironmentVariableW(L"AC6VR_TEST_STATIC_SEAT",flag,32))
                        strafePulse=reinterpret_cast<StrafePulse>(GetProcAddress(boot,"GarageStrafeTrial"));
                }
                const auto hooks=MH_Initialize(); // the test eyes hook the device before the first present
                attached=garageReady && (!coreInspect || acTestManual || inspection.send) && (!acTestManual || manualConnect) &&
                         (hooks==MH_OK || (testEyes.on() && hooks==MH_ERROR_ALREADY_INITIALIZED)) && attachCamera();
                if(attached){attachStrafe();attachArms();}
                if(attached && acTest){
                    inspection.review.acTest=true;
                    inspection.review.operation=acTestOperation;
                    if(acTestManual){
                        menu::trace.manual=true;
                        enableGamePad();
                        LOGI("AC TEST manual, no garage input substitution");
                    }else if(acTestOperation) LOGI("AC TEST OPERATION route, reviewed keyboard steps only");
                    else{
                        inspection.requestTest=requestAcTest;
                        inspection.released=acTestReleased;
                        enableGamePad(true);
                    }
                }
                if(attached) garageReady(TRUE);
            }
        }
        const auto obs=coreGarage && attached ? consume() : Observed{};
        if(coreGarage && attached){logSwitches(obs);followScene();followReport();rehearseArms();rehearseHold();}
        // Both eyes of the fight without a headset (test_eyes.hpp): the right one is drawn when this present
        // is left, after every reader of the game's own picture.
        const bool eyes=testEyes.on() && attached;
        if(eyes){
            inPresent=true; // cleared in finish()
            ReplayStereoPresentScope(true);
            followPicture(obs);
            testEyes.begin(f,obs,picturePair,active,presented);
        }
        const AtExit drawEyes{[&]{
            if(!eyes) return;
            const bool go=!closing && inspection.acTestStarted && !inspection.stale && operationRecord.running(GetTickCount64()) &&
                testDisplay.phase==actest::DisplayProbe::Phase::done && !strafePulse && !nativeStop.observing() && !seatHud.armed() &&
                (!seatCalibration || nativeStrafe || seatTrial.finished()) && !inspect::Session::exists(coreFolder+L"inspect.stop");
            testEyes.end(f,sc,kRecordColumns,go,active,presented,
                [&](uint64_t now,bool both){pairShown=both;recordState(sessionRecord,now,obs,both?4:3,true,both,false,false,nullptr);});
            reportState(obs,testEyes.showing()?4:3,true,testEyes.showing(),false,false,nullptr);
            if(testEyes.showing()) corelog::enabled=false; // its readbacks would be replayed for the right eye as well
        }};
        std::optional<corepose::Candidate> training;
        trainingview::MountFrame mountFrame;
        actest::turn::Motion turnMotion{};
        if(!coreFolder.empty() && !holdQuiet){
            rig::frame(coreFolder);
            corereads::frame(coreFolder);
            Eye projection{};
            bool valid=obs.reads==1 && obs.writes==1 && obs.base.usable() && obs.fov>.1f && obs.fov<3.14f;
            if(valid){
                projection.optical=obs.base;
                projection.u=std::tan(obs.fov*.5f);
                projection.d=-projection.u;
                projection.r=projection.u*float(f.width)/float(f.height);
                projection.l=-projection.r;
            }
            const bool movingSurvey=acTestOperation && movingSeat && operationRecord.running(GetTickCount64());
            const bool preTrainer=acTestOperation && nativeStrafe && !inspection.acTestStarted &&
                !closing && !inspection.stale && inspection.trainer.next<2;
            const auto soloWait=preTrainer && !inspection.trainer.pending ? actest::soloWait(
                inspection.phase==inspect::Session::Phase::Settle,inspection.trainer.next,
                inspection.trainer.lastImage,inspection.number,GetTickCount64(),inspection.until):0;
            corelog::present(q,coreFolder,valid?&projection:nullptr,movingSurvey,preTrainer,soloWait);
            // Keep numbering Present callbacks even if the bounded mesh CSV is full.
            if(acTestManual || acTestOperation){
                manualFrame=std::max(manualFrame+1,corelog::lastFrame);
                const bool measuring=inspection.acTestStarted && !closing && !inspection.stale &&
                    GetTickCount64()<manualDisplay.until &&
                    inspect::foreground(static_cast<HWND>(sc->get_hwnd())) &&
                    !inspect::Session::exists(coreFolder+L"inspect.stop");
                const auto poseBegin=measuring?viewTimingQpc():0;
                training=corelog::trainingPose(q,manualFrame,measuring,mountSeat?&mountFrame:nullptr,
                                              presentTime.QuadPart);
                turnMotion.timed=recordViewTiming(coreFolder,manualFrame,presentTime.QuadPart,obs,measuring,
                                                  training?training->frame:0,poseBegin);
                if(!turnMotion.timed){
                    static bool warned=false;
                    if(!warned){warned=true;LOGW("AC TEST camera timing unavailable");}
                }
                // Test option only: a hidden core has no draws to read the seat from.
                static const bool carrySeat=[]{
                    wchar_t v[2]{};
                    return GetEnvironmentVariableW(L"AC6VR_TEST_CORE_HIDE",v,2)==1 && v[0]==L'1';
                }();
                if(carrySeat && acTestOperation && seatCalibration){
                    static coretest::SeatPose seatPose;
                    const auto before=seatPose.carried();
                    training=seatPose.next(training,coretest::actor(mem::process()),manualFrame,
                                           measuring && coretest::hidden(obs.coreExterior));
                    if(!before && seatPose.carried())
                        LOGI("AC TEST seat pose carried by game memory from frame=%u agreed=%u",
                             manualFrame,seatPose.agreement());
                }
            }
        }
        if(coreGarage){
            auto now=GetTickCount64();
            actest::cost::trace.bind(manualFrame,now-operationRecord.start);
            static unsigned garageFrames=0,sceneFrames=0;
            static bool slow=false;
            ++garageFrames;
            if(!seen && !slow && now-start>=20000 && garageFrames<400){
                slow=true;
                LOGI("Slow garage start, allowing extra load time at %u frames",garageFrames);
            }
            if(attached && !seen){
                if(obs.reads || obs.writes){
                    garageReady(FALSE);
                    seen=now;
                    if(acTestManual){
                        manualOrigin=manualFrame;
                        std::ofstream origin((coreFolder+L"menu-origin.tsv").c_str(),std::ios::binary);
                        origin<<"coreFrame\tclockMs\n"<<manualOrigin<<'\t'<<seen<<'\n';
                        origin.close();
                        if(!origin) LOGW("Manual origin log unavailable");
                    }
                    LOGI("Core garage camera detected, no further input");
                    if(memoryHold) LOGI("Memory hold: garage reached, waiting for an external close (limit %u min)",holdMinutes);
                }
            }
            if(seen) ++sceneFrames;
            const auto titleDeadline=slow?115000ull:80000ull;
            const bool ready=seen && now-seen>=(acTestOperation?12000ull:8000ull) && (!slow || sceneFrames>=100);
            if(coreInspect){
                auto hwnd=static_cast<HWND>(sc->get_hwnd());
                bool keep=attached && (acTestManual || (acTestOperation && inspection.acTestStarted) ||
                    (corelog::enabled && corelog::copying &&
                    now-start<inspect::Review::totalMs && (seen || now-start<titleDeadline)));
                try{
                    if(acTestManual){
                        if(keep && !closing && now>=inspection.nextPoll){
                            inspection.nextPoll=now+100;
                            keep=!inspect::Session::exists(coreFolder+L"inspect.stop");
                        }
                        const bool focused=inspect::foreground(hwnd);
                        if(keep && !closing && ready && focused && !inspection.acTestStarted && !menu::trace.attempted){
                            keep=manualConnect && menu::trace.begin(coreFolder,hwnd,manualOrigin,manualFrame,seen) &&
                                 (menu::trace.menuExpired || manualConnect(menu::directInput));
                            if(keep && !menu::trace.menuExpired) LOGI("AC TEST manual input ready, origin frame=%u",manualOrigin);
                        }
                        if(seen && !closing){
                            manualDisplay.tick(coreFolder,keep,f,manualFrame,presentTime.QuadPart,now,seen,
                                               inspection.acTestStarted,testDisplay.phase==actest::DisplayProbe::Phase::seek,
                                               focused,ready && menu::trace.attempted);
                            if(keep && inspection.acTestStarted && !menu::trace.combat){
                                manualcamera::trace.endMs=manualDisplay.until-seen;
                                menu::trace.beginCombat(coreFolder,manualFrame,now);
                            }
                            if(keep && ready && menu::trace.attempted)
                                menu::trace.presentSteam(coreFolder,manualFrame,now,presentTime.QuadPart,focused);
                            const bool ok=keep && focused ?
                                manualcamera::record(coreFolder,manualFrame-manualOrigin,now-seen,obs,
                                                     presentTime.QuadPart,manualFrame) : manualcamera::flush();
                            static bool warned=false;
                            if(!ok && !warned){warned=true;LOGW("Manual camera log unavailable");}
                        }
                    }else if(keep && !closing && ready){
                        const auto before=inspection.phase;
                        keep=inspection.tick(coreFolder,hwnd,f.queue,f.backBuffer,
                                             acTestOperation?manualFrame:corelog::lastFrame,now,inspect::foreground);
                        if(garageHudMode==garagehud::Mode::Commands && !garageCommands.finished &&
                           (garageCommands.running || before==inspect::Session::Phase::Await))
                            garageCommands.tick(coreFolder,inspection,before,keep,inspect::foreground(hwnd),
                                f,sc,manualFrame,garageFrames,presentTime.QuadPart,now);
                    }else if(keep && !closing && now>=inspection.nextPoll){
                        inspection.nextPoll=now+200;
                        keep=!inspect::Session::exists(coreFolder+L"inspect.stop");
                    }
                    if(acTestOperation && inspection.acTestStarted && keep && !closing){
                        const auto before=manualDisplay.index;
                        const bool separating=testDisplay.phase==actest::DisplayProbe::Phase::seek || seatHud.armed();
                        static bool lagPreviewUsed=false;
                        auto lag=partlag::Action::regular;
                        if(!lagPreviewUsed && !separating && movingSeat && seatCalibration && partshape::enabled &&
                           partlag::requested() && !inspection.stale && operationRecord.running(now) &&
                           !manualDisplay.stopped && !manualDisplay.busy && now>=manualDisplay.next &&
                           obs.reads==1 && obs.writes==1 && !obs.drawn && turnMotion.timed){
                            lag=partlag::decide(manualFrame,obs.calibrationSource,now-operationRecord.start,
                                now-manualDisplay.next,partlag::savedFrame,obs.base,training?&*training:nullptr);
                            if(lag==partlag::Action::align)manualDisplay.poll=now;
                        }
                        keep=!inspection.stale && operationRecord.tick(coreFolder,manualDisplay,f,obs,
                            manualFrame,presentTime.QuadPart,now,
                            separating || lag==partlag::Action::hold,
                            [hwnd]{return inspect::foreground(hwnd);},
                            [](menu::steam::Sample& s){return operationRecord.api.poll(s);});
                        if(lag==partlag::Action::align && manualDisplay.index!=before && manualDisplay.busy){
                            lagPreviewUsed=true;
                            LOGI("AC TEST part lag preview queued frame=%u image=%u",manualFrame,manualDisplay.index);
                        }
                        if(corelook::mode && manualDisplay.index!=before){
                            corelook::image=manualDisplay.index;
                            const auto l=corelook::after(corelook::mode,manualDisplay.index-1);
                            LOGI("Seat look image=%u yaw=%.0f pitch=%.0f core=%s",manualDisplay.index,l.yaw,l.pitch,obs.coreExterior);
                        }
                        if(manualDisplay.index!=before && manualDisplay.busy &&
                           manualDisplay.blit.TrackReadback(f.queue))
                            previewFenceIndex=manualDisplay.index;
                    }
                }catch(...){keep=false;}
                bool confirmedSeat=false;
                bool stoppedFrame=false;
                if((acTestManual || acTestOperation) && inspection.acTestStarted){
                    // The acceptance Present has no armed interval yet. Record a gap,
                    // never a previous pose. Flat eyes are diagnostic references only.
                    const bool measuring=keep && !closing && !inspection.stale &&
                        now<manualDisplay.until && inspect::foreground(hwnd) &&
                        !inspect::Session::exists(coreFolder+L"inspect.stop");
                    const bool ok=measuring ? seatProbe.record(coreFolder,manualFrame,presentTime.QuadPart,
                        obs,training?&*training:nullptr) : seatProbe.flush();
                    actest::cost::trace.mark(actest::cost::Seat);
                    static bool warned=false;
                    if(!ok && !warned){warned=true;LOGW("AC TEST seat diagnostics unavailable");}
                    if(acTestOperation && strafePulse && operationRecord.start){
                        const auto elapsed=now-operationRecord.start;
                        auto& steam=operationRecord.api;
                        menu::steam::Handle devices[16]{};
                        auto in=steam.module && steam.pipe()>0?steam.input():nullptr;
                        const int pads=in?steam.connected(in,devices):-1;
                        actest::cost::trace.mark(actest::cost::Devices);
                        const bool eligible=measuring && ok && operationRecord.running(now) &&
                            inspection.trainer.done() && inspection.operationConfirmed &&
                            hwnd==inspection.window && pads==0;
                        auto seat=training?training->spine:Camera{};
                        if(training)seat.position=training->eye;
                        const bool nativeRead=nativeStrafe && !obs.calibrationSource &&
                            obs.nativeView.confirmed(manualFrame,obs.base,obs.fov,seat);
                        bool valid=eligible && testDisplay.phase==actest::DisplayProbe::Phase::done &&
                            testDisplay.hudHits && testDisplay.header.coreFrame && training &&
                            training->frame==manualFrame && obs.reads==1 && obs.writes==1 &&
                            !obs.drawn && obs.base.usable() &&
                            (nativeStrafe ? (!obs.calibrationSource && !operationRecord.camera.failed &&
                                turnMotion.timed && obs.timingId &&
                                strafeSeat.accept(elapsed,manualFrame,obs.nativeView.source,nativeRead)) :
                                strafeSeat.accept(elapsed,manualFrame,obs.calibrationSource,
                                                  trainingview::groundSeat(obs.base))) &&
                            std::abs(obs.fov-.7853982f)<.001f;
                        const bool spawn=nativeStrafe ?
                            seatTrial.nativeSpawn(obs.base,obs.fov,seat,manualFrame,obs.nativeView) :
                            seatTrial.spawn(obs.base,obs.fov,seat,obs.calibrationSource!=0);
                        // Initial display readback may outlast 2.5 s. Never count a
                        // pending Present or postpone a failed eligibility check.
                        const bool pending=eligible && elapsed>=2500 && elapsed<3500 &&
                            testDisplay.phase!=actest::DisplayProbe::Phase::done;
                        bool nativeReady=false;
                        if(nativeStrafe && !pending){
                            const auto check=seatTrial.update(manualFrame,now,elapsed,training?training->model:0,
                                obs.base,obs.fov,seat,valid,false,true,&obs.nativeView);
                            if(check && (!check->observeOnly || !armTrainingView(*check,hwnd)))seatTrial.cancel();
                            valid=valid && !seatTrial.finished() && (elapsed<5000 || (nativeRead && check));
                            nativeReady=valid && nativeRead && check.has_value();
                        }
                        const auto result=pending?0:strafePulse(hwnd,now,elapsed,manualFrame,training?training->model:0,
                            elapsed<2500?eligible:valid,spawn,obs.base.position.x,seat.position.x);
                        actest::cost::trace.mark(actest::cost::Pulse);
                        static int prior=-2;
                        if(nativeStrafe){
                            static int64_t priorPresent{};
                            static actest::turn::Evidence priorPair{};
                            const auto& pair=actest::turn::latest;
                            const bool presentPair=pair.pair(manualFrame,priorPresent,presentTime.QuadPart);
                            if(result<0){
                                const auto& why=seatTrial.rejection();
                                const bool denied=why.nativeTurnOnly && nativeStopRecorded(presentTime.QuadPart);
                                const bool watch=denied && eligible && nativeRead && seatHud.window.target==5900 &&
                                    !seatHud.closed && !seatHud.armed() && !seatHud.rotation.selected &&
                                    nativeStop.begin(manualFrame,elapsed,presentTime.QuadPart,prior,result,
                                                     seatTrial,priorPair,priorPresent,pair);
                                stoppedFrame=watch;
                                LOGI("AC TEST native rejection core=%u elapsed=%llu qpc=%lld prior=%llu dtMs=%llu reason=%s only=%u position=%.8f forward=%.8f checked=%llu mask=%d denied=%u watch=%u",
                                    manualFrame,elapsed,(long long)presentTime.QuadPart,why.prior,why.dt,
                                    why.reason?why.reason:"unconfirmed",unsigned(why.nativeTurnOnly),
                                    why.position,why.forward,obs.nativeView.source,prior,unsigned(denied),unsigned(watch));
                            }
                            confirmedSeat=nativeReady && result==3 && presentPair &&
                                (!seatHud.armed() || (priorPair.frame+1==manualFrame &&
                                 pair.sample==priorPair.sample+1 && pair.player.follows(priorPair.player) &&
                                 pair.trainer.follows(priorPair.trainer)));
                            if(seatHud.armed() || (elapsed>=5900 && elapsed<=6000))
                                LOGI("AC TEST native strafe frame=%u elapsed=%llu source=%llu checked=%llu pair=%u sample=%u ready=%u mask=%d",
                                    manualFrame,elapsed,obs.calibrationSource,obs.nativeView.source,
                                    unsigned(presentPair),pair.sample,unsigned(confirmedSeat),result);
                            priorPresent=presentTime.QuadPart;
                            priorPair=presentPair?pair:actest::turn::Evidence{};
                        }
                        if(prior!=result){
                            LOGI("AC TEST strafe trial elapsed=%llu consumed=%d pads=%d eligible=%d valid=%d spawn=%d",
                                elapsed,result,pads,int(eligible),int(valid),int(spawn));
                            prior=result;
                        }
                        if(result<0 || elapsed>=7950)strafePulse=nullptr;
                    }else if(acTestOperation && nativeStop.observing() && operationRecord.start){
                        auto& steam=operationRecord.api;
                        menu::steam::Handle devices[16]{};
                        auto in=steam.module && steam.pipe()>0?steam.input():nullptr;
                        stoppedFrame=measuring && ok && operationRecord.running(now) && inspection.trainer.done() &&
                            inspection.operationConfirmed && hwnd==inspection.window && in &&
                            steam.connected(in,devices)==0 && !operationRecord.camera.failed &&
                            turnMotion.timed && obs.timingId && !obs.calibrationSource && !obs.drawn &&
                            obs.reads==1 && obs.writes==1 && training && training->frame==manualFrame &&
                            training->model==8070 && !obs.nativeView.source;
                    }
                    if(acTestOperation && mountSeat && operationRecord.start){
                        const auto elapsed=now-operationRecord.start;
                        const bool valid=measuring && ok && !operationRecord.camera.failed &&
                            operationRecord.running(now) && inspection.trainer.done() &&
                            inspection.operationConfirmed && hwnd==inspection.window &&
                            testDisplay.phase==actest::DisplayProbe::Phase::done &&
                            testDisplay.header.coreFrame && testDisplay.hudHits &&
                            training && training->frame==manualFrame &&
                            obs.reads==1 && obs.writes==1 && !obs.drawn;
                        auto root=training?training->spine:Camera{};
                        if(training) root.position=training->eye;
                        const bool finished=mountTrial.finished();
                        const float beforeZ=mountTrial.anchorZ();
                        auto cmd=mountTrial.update(manualFrame,now,elapsed,obs.base,obs.fov,root,
                                                   mountFrame,valid,obs.calibrationSource);
                        if(!beforeZ && mountTrial.anchorZ())
                            LOGI("AC TEST mount anchor frame=%u z=%.9g pad=relative",manualFrame,double(mountTrial.anchorZ()));
                        if(cmd && !armTrainingView(*cmd,hwnd)){
                            mountTrial.cancel("arm-failed");
                            cmd.reset();
                        }
                        if(!finished && elapsed>=2500)
                            LOGI("AC TEST mount comparison frame=%u elapsed=%llu from=%llu next=%u readFixed=%u state=%s refs=%u checks=%u age=%llu",
                                manualFrame,elapsed,obs.calibrationSource,unsigned(bool(cmd)),
                                unsigned(trainingview::matches(obs.base,mountTrial.opticalTarget())),
                                mountTrial.state,unsigned(mountFrame.evidence),mountTrial.samples(),
                                mountTrial.lastCheck()?now-mountTrial.lastCheck():0ull);
                        if(!finished && mountTrial.finished()) LOGI("AC TEST mount closed reason=%s",mountTrial.state);
                        if(finished && elapsed<10000 && !obs.calibrationSource &&
                           mountTrial.restored(obs.base,obs.fov)){
                            static bool restored=false;
                            if(!restored) LOGI("AC TEST mount native confirmed frame=%u",manualFrame);
                            restored=true;
                        }
                    }
                    if(acTestOperation && seatCalibration && !nativeStrafe && operationRecord.start){
                        const auto elapsed=now-operationRecord.start;
                        const bool activeTrial=measuring && ok && operationRecord.running(now) &&
                            testDisplay.phase==actest::DisplayProbe::Phase::done &&
                            testDisplay.header.coreFrame && testDisplay.hudHits &&
                            training && training->frame==manualFrame &&
                            obs.reads==1 && obs.writes==1 && !obs.drawn &&
                            (!obs.calibrationSource || obs.calibrationSource+1==manualFrame);
                        auto seat=training?training->spine:Camera{};
                        if(training)seat.position=training->eye;
                        auto arm=seatTrial.update(manualFrame,now,elapsed,training?training->model:0,
                            obs.base,obs.fov,seat,activeTrial,obs.calibrationSource!=0,movingSeat);
                        if(arm && !armTrainingView(*arm,hwnd)){
                            seatTrial.cancel();
                            if(!movingSeat) LOGI("AC TEST static arm rejected frame=%u issued=%llu",manualFrame,arm->issued);
                            arm.reset();
                        }
                        if(movingSeat && !arm && obs.calibrationSource){
                            const auto& stop=seatTrial.rejection();
                            if(stop.reason && stop.frame==manualFrame)
                                LOGI("AC TEST moving rejection core=%u prior=%llu dtMs=%llu reason=%s position=%.8f forward=%.8f",
                                     manualFrame,stop.prior,stop.dt,stop.reason,stop.position,stop.forward);
                        }
                        if(!movingSeat && obs.staticMiss.source){
                            const auto& m=obs.staticMiss;
                            LOGI("AC TEST static write rejected frame=%u source=%llu issued=%llu checked=%llu taken=%u writes=%u",
                                 manualFrame,m.source,m.issued,m.checked,unsigned(m.taken),obs.writes);
                        }
                        const bool atSeat=arm && !seatTrial.finished() && activeTrial && !operationRecord.camera.failed &&
                            obs.calibrationSource && obs.calibrationSource==manualFrame-1 &&
                            (movingSeat?trainingview::groundSeat(obs.base):seatTrial.atRest(obs.base));
                        if(corelog::compareExterior && atSeat) corelog::armExterior(manualFrame);
                        if(seatHud.requested()) confirmedSeat=atSeat;
                        if(confirmedSeat && movingSeat && arm)turnMotion.next=arm->seat;
                        if(movingSeat && (obs.calibrationSource || arm))
                            LOGI("AC TEST moving seat frame=%u elapsed=%llu from=%llu next=%u readAtSeat=%u",
                                 manualFrame,elapsed,obs.calibrationSource,unsigned(arm.has_value()),
                                 unsigned(trainingview::groundSeat(obs.base)));
                        else if(obs.calibrationSource || arm)
                            LOGI("AC TEST static seat frame=%u elapsed=%llu from=%llu next=%u readAtSeat=%u",
                                 manualFrame,elapsed,obs.calibrationSource,unsigned(arm.has_value()),
                                 unsigned(seatTrial.atRest(obs.base)));
                    }
                }
                if(acTestManual){
                    if(!menu::trace.update(manualFrame,keep && !closing))
                        keep=false;
                    if((!keep || inspection.acTestStarted || menu::trace.menuExpired) && manualConnect){
                        if(menu::trace.menuExpired) LOGI("AC TEST menu input deadline reached");
                        manualConnect(nullptr);
                        manualConnect=nullptr;
                    }
                }
                if(acTest && !acTestOperation && !acTestManual && inspection.testRequestImage) reportAcTest();
                actest::cost::trace.mark(actest::cost::DisplayBegin);
                if(acTest && inspection.acTestStarted)
                    testDisplay.tick(coreFolder,true,keep && !closing && !inspection.stale,sc,f,obs,
                                     (acTestManual || acTestOperation)?manualFrame:corelog::lastFrame,
                                     presentTime.QuadPart,active);
                actest::cost::trace.mark(actest::cost::Display);
                if(acTestOperation && nativeStrafe && nativeStop.observing()){
                    // CPU pass list only. Never arm SeatHudCapture, delta replay, or a HUD redirect.
                    namespace trace=passes::hudtrace;
                    using Action=actest::NativeStop::Action;
                    const auto elapsed=now-operationRecord.start;
                    const auto& pair=actest::turn::latest;
                    auto seat=training?training->spine:Camera{};
                    if(training)seat.position=training->eye;
                    const bool qualified=stoppedFrame && !strafePulse && seatTrial.finished() &&
                        inspection.acTestStarted && keep && !closing && !inspection.stale &&
                        testDisplay.phase==actest::DisplayProbe::Phase::done &&
                        testDisplay.header.present==61 && testDisplay.header.coreFrame &&
                        testDisplay.hudHits==1 && testDisplay.dir==coreFolder &&
                        trace::watching.load() && trace::deltaEnabled && !trace::deltaReady.load() &&
                        trace::deltaMode==huddelta::Mode::group && f.width==1920 && f.height==1080 &&
                        q->get_native() && q->get_native()==trace::queueId.load() && back.handle &&
                        !inspect::Session::exists(coreFolder+L"inspect.stop");
                    auto action=nativeStop.step(manualFrame,elapsed,presentTime.QuadPart,pair,
                                                qualified,obs.base,obs.fov,seat);
                    if(action==Action::begin || action==Action::finish){
                        const bool begin=action==Action::begin;
                        const bool clean=trace::epoch.load()==(begin?0u:61u);
                        if(clean)trace::present(coreFolder,q->get_native(),back.handle,f.width,f.height,
                            manualFrame,presentTime.QuadPart,begin?60:61,begin,false,true);
                        LOGI("AC TEST native stopped passes stage=%s core=%u elapsed=%llu qpc=%lld sample=%u clean=%u matched=0",
                             begin?"begin":"finish",manualFrame,elapsed,(long long)presentTime.QuadPart,
                             pair.sample,unsigned(clean));
                        if(!clean)action=Action::abort;
                    }
                    if(action==Action::finish || action==Action::abort){
                        if(action==Action::abort)LOGW("AC TEST native stopped passes rejected core=%u",manualFrame);
                        if(action==Action::abort)nativeStop.cancel();
                        trace::stop();seatHud.closed=true;
                    }
                }else if(acTestOperation && inspection.acTestStarted && seatHud.requested()){
                    seatHud.tick(testDisplay,coreFolder,sc,f,obs,manualFrame,presentTime.QuadPart,
                        now,now-operationRecord.start,q->get_native(),back.handle,
                        keep && !closing && !inspection.stale && operationRecord.running(now),confirmedSeat,active,turnMotion);
                }else if(acTestOperation && inspection.acTestStarted){
                    const bool seek=testDisplay.phase==actest::DisplayProbe::Phase::seek;
                    passes::hudtrace::present(coreFolder,q->get_native(),back.handle,f.width,f.height,
                        manualFrame,presentTime.QuadPart,testDisplay.presents,seek,
                        testDisplay.header.coreFrame==manualFrame,keep && !closing && !inspection.stale);
                    passes::hudtrace::contribution::tick(testDisplay,f,manualFrame,keep && !closing && !inspection.stale);
                }
                actest::cost::trace.mark(actest::cost::Hud);
                if(!keep && !closing){
                    if(acTestOperation){
                        passes::hudtrace::stop();
                        operationRecord.close();
                        if(!actest::cost::trace.finish(coreFolder))LOGW("AC TEST Present timings unavailable");
                        if(movingSeat && !actest::drawcost::trace.finish(coreFolder))
                            LOGW("AC TEST draw survey timings unavailable");
                        stopViewTiming();
                        seatProbe.flush();
                        // Require both the published ticket and the GPU fence after the last readback.
                        auto& m=manualDisplay;
                        const bool ready=m.index && previewFenceIndex==m.index && !m.busy && m.thumb &&
                            m.history[m.index % m.history.size()].index==m.index;
                        const bool previews=ready && m.blit.TryRetire();
                        if(previews) m.thumb.Reset();
                        // Leave capture targets to the existing swapchain callback.
                        const bool mirror=ervr::TryRetireTestMirror();
                        LOGI("AC TEST graphics retired previews=%d mirror=%d",int(previews),int(mirror));
                    }
                    if(acTestManual){
                        stopManual();closing=true;
                        LOGI("Manual recording stopped, leaving game open");
                        return;
                    }
                    if(acTest) cancelAcTest();
                    if(garageReady) garageReady(FALSE);
                    DWORD owner=0;
                    GetWindowThreadProcessId(hwnd,&owner);
                    if(owner==GetCurrentProcessId()){
                        closing=true;
                        LOGI("Inspection closed after %u images",inspection.number);
                        PostMessageW(hwnd,WM_CLOSE,0,0);
                    }
                }
                return;
            }
            // One game-only backbuffer per automated run. No desktop capture.
            static bool captured=false;
            bool stockQueued=false;
            if(!captured && attached && !coreFolder.empty() &&
               ((ready && corelog::projectionFrame) || (seen && now-seen>=(slow?30000:10500)) ||
                (!seen && now-start+5000>=titleDeadline))){
                captured=true;
                const auto file=coreFolder+(seen?L"garage.ppm":L"menu.ppm");
                bool ok=Dx12DumpBackbuffer(f.queue,f.backBuffer,file.c_str());
                stockQueued=ok && ready && seen;
                LOGI("Garage sample camera=%d captured=%d projectedFrame=%u",int(seen!=0),int(ok),corelog::projectionFrame);
                if(ok && corelog::projectionFrame){
                    auto id=std::to_string(corelog::projectionFrame)+"\n";
                    corelog::save(coreFolder,id.data(),id.size(),true,L"garage-frame.txt");
                }
            }
            bool garagePending=false;
            if(garageHudMode==garagehud::Mode::Dual && (stockQueued || garageDual.pending())){
                auto hwnd=static_cast<HWND>(sc->get_hwnd());
                garagePending=garageDual.tick(coreFolder,stockQueued,attached && !closing && seen &&
                    now-seen<33000 && inspect::foreground(hwnd),sc,f,obs,corelog::lastFrame,
                    presentTime.QuadPart,now,active);
            }
            // Only the bounded garage sample is traced in a hold. Then the game idles.
            if(memoryHold && captured && seen && !holdQuiet){
                holdQuiet=true;
                corelog::enabled=false;
                LOGI("Memory hold: core trace stopped after the garage sample");
            }
            const bool stop=memoryHold?ac6::hold::close(attached,seen,now-start,titleDeadline,holdMinutes):
                (!attached || (seen && captured && !garagePending && now-seen>=12000) ||
                 (seen && now-seen>=33000) || (!seen && now-start>titleDeadline));
            if(!closing && stop){
                if(memoryHold && attached && now-start>=ac6::hold::limitMs(holdMinutes))
                    LOGI("Memory hold limit of %u min reached",holdMinutes);
                auto hwnd=static_cast<HWND>(sc->get_hwnd());
                DWORD owner=0;
                GetWindowThreadProcessId(hwnd,&owner);
                if(owner==GetCurrentProcessId()){
                    closing=true;
                    if(garageReady) garageReady(FALSE);
                    LOGI("Core garage normal shutdown requested");
                    PostMessageW(hwnd,WM_CLOSE,0,0);
                }
            }
        }
        return;
    }
    if(!attempted){
        attempted=true;
        if(replay && !mock) status.open();
        ID3D12Device *fromBuffer=nullptr,*fromQueue=nullptr;
        f.backBuffer->GetDevice(IID_PPV_ARGS(&fromBuffer));
        f.queue->GetDevice(IID_PPV_ARGS(&fromQueue));
        bool matched=fromQueue==f.device;
        LOGI("native device match: queue=%d buffer=%d",matched,fromBuffer==f.device);
        if(fromBuffer) fromBuffer->Release();
        if(fromQueue) fromQueue->Release();
        if(!matched){status.set(-1);return;}
        LOGI("AC6 D3D12 %ux%u format=%d mode=%s",f.width,f.height,int(f.format),mock?"mock":replay?"replay":"probe");
        attached=attachCamera();
        if(attached){attachStrafe();attachArms();}
        if(!attached) status.set(-1);
        if(attached && replay && !mock){
            if(keeper.first(openHeadset(f),GetTickCount64())==relink::Keeper::Now::fine) status.set(1);
            else {status.set(-2);LOGE("OpenXR initialization failed, no camera requests");}
        }
        if(garage){
            if(auto boot=GetModuleHandleW(L"AC6VRBoot.dll"))
                garageReady=reinterpret_cast<GarageReady>(GetProcAddress(boot,"GarageReady"));
            if(garageReady) garageReady(attached && (mock || display));
        }
    }
    if(!attached) return;
    auto obs=consume();
    followPicture(obs);
    logSwitches(obs);
    if(garageReady && (obs.reads || obs.writes)){garageReady(FALSE);garageReady=nullptr;}
    if(mock && garageReady){
        static ULONGLONG launch=GetTickCount64();
        static unsigned index=0;
        if(index<3 && GetTickCount64()-launch>=16500+index*13000){
            DWORD owner=0;
            GetWindowThreadProcessId(GetForegroundWindow(),&owner);
            LOGI("Menu sample %u foreground=%d",index,owner==GetCurrentProcessId());
            auto file=folder+L"menu-"+std::to_wstring(index++)+L".ppm";
            Dx12DumpBackbuffer(f.queue,f.backBuffer,file.c_str());
        }
    }
    {
        // Body camera (ac6_body.hpp): one line per change of state, never per frame.
        static const char* bodyIssueLogged=nullptr;
        static unsigned bodyIssueLines=0;
        if(obs.writes && obs.bodyIssue!=bodyIssueLogged && bodyIssueLines<200){
            bodyIssueLogged=obs.bodyIssue;
            ++bodyIssueLines;
            LOGI("Body camera: %s",*obs.bodyIssue?obs.bodyIssue:"following the AC torso");
        }
    }
    bool stable=lastWidth==f.width && lastHeight==f.height && obs.reads==1 && obs.writes==1 &&
                obs.base.usable() && obs.fov>cinemaview::kNarrowest && obs.fov<3.14f &&
                dot(obs.base.position,obs.base.position)>0.25f;
    if((mock && !mockFrames) || (garage && !mock && !submitted && !wasArmed && scene::awaitsGarageView(sceneNow)))
        stable=stable && std::abs(obs.fov-.48869f)<.001f;
    const auto calmBefore=steady;
    steady=stable ? std::min(steady+1,360u) : 0;
    if(!mock) logCalm(calmBefore,obs.reads,obs.writes,obs.fov);
    // Compile cockpit shaders and read the assets before any replay lists
    // are pending. Doing it during the first eye can trip the GPU watchdog.
    if(garage && mock && !mockFrames && steady==60 && !simulated.ensure(f))
        LOGE("Unable to prepare mock eye buffers");
    if(lastWidth!=f.width || lastHeight!=f.height)
        LOGI("game output %ux%u desiredHD=%d",f.width,f.height,requestHD);
    lastWidth=f.width;
    lastHeight=f.height;
    if(++frames%300==1){
        auto p=obs.base.position;
        LOGI("frame=%u read=%u write=%u xyz=%.3f %.3f %.3f fov=%.4f stable=%u pairs=%u",
             frames,obs.reads,obs.writes,p.x,p.y,p.z,obs.fov,steady,submitted);
        if(!replay) LOGI("named shaders %u/%u",namedCount.load(),pipelineCount.load());
    }
    if(tracePasses) passes::frame(q->get_native(),frames);
    if(replay && !mock){
        if(!viewmode::desktop()) keepHeadset(f);
        else if(display && !display->fits(f)){   // the size of the window or of the screen was changed in the game
            display->disconnect();
            LOGI("Display: another size of the window, taken=%d",display->connect(f,{}));
        }
    }
    if(!display && !mock) return;
    inPresent=true;
    ReplayStereoPresentScope(true);
    // Private development mode. Explicitly arm in a stable mission only.
    if(mock && mockFrames && mockFrames<mockLimit && !stable){
        LOGW("mock cancelled: camera transition");
        mockFrames=mockLimit;
    }
    // The launcher's F8 permit is independent of the stability check.
    // Never classify a short loss of the latter as explicit exit. A load, a film
    // and the garage's menus are one: the same way out as F8, and back by itself.
    const bool permit=!mock && missionEnabled();
    const auto view=mock?scene::View{}:followView(permit,obs);
    const bool calm=steady>=view.calm;
    // On the monitor the normal view and the cutscenes are the game's own picture, untouched.
    const bool bare=viewmode::desktop() && (!viewmode::cockpit() || (sceneNow.known && sceneNow.cut));
    const bool enabled=permit && !bare && view.flat==scene::Panel::none && (calm || seatPresentation.needsMount());
    bool armed=calm && (mock ? mockFrames<mockLimit : enabled);
    active=armed && (!mock || mockFrames>=80);
    // On the monitor the last pictures from the seat are still on their way when the camera is given back: with the cabin, too.
    presented=(armed || viewmode::desktop()) && picturePair ? &*picturePair : nullptr;
    lighter(f);
    worldGoes(false);
    secondEye=false;
    ReplayStereoFrameEnd();
    ReplayStereoOnPresent(f);
    framecost::cpu(framecost::Cpu::front);
    if(mock){
        if(armed){
            ++mockFrames;
            bool ready=presented && active && ReplayStereoCanSubmit();
            if(motion && presented && (mockFrames==20 || mockFrames==60)){
                auto name=folder+(mockFrames==20?L"moving-reference-L.ppm":L"moving-reference-R.ppm");
                Dx12DumpBackbuffer(f.queue,f.backBuffer,name.c_str());
            }
            if(presented && (mockFrames==30 || mockFrames==70)){
                auto name=folder+(mockFrames==30?L"reference-L.ppm":L"reference-R.ppm");
                Dx12DumpBackbuffer(f.queue,f.backBuffer,name.c_str());
            }
            if(mockFrames%30==1)
                LOGI("mock %u fov=%.4f camera=%d blocker=%s pairs=%u",mockFrames,obs.fov,
                     presented!=nullptr,presented?ReplayStereoBlocker():"no readback",submitted);
            bool burst=garage && mockFrames>=burstStart && mockFrames<mockLimit;
            bool left=false,both=false;
            // The same recorder on the mock's own images: its check without a headset.
            if(burst && mockFrames==burstStart && hmdrecord::Recorder::requested())
                sessionRecord.start(folder,kRecordColumns);
            const auto record=[&](int which){
                using hmdrecord::Shot;
                if(sessionRecord.active() && presented && simulated.output[which])
                    sessionRecord.image(f.queue,simulated.output[which],D3D12_RESOURCE_STATE_RENDER_TARGET,
                        which==0?Shot::left:which==1?Shot::right:Shot::hud,GetTickCount64(),presented->time);
            };
            if(ready){
                if(burst){
                    // The same source as the headset's. A garage has no enemy: AC6VR_TEST_MARKER.
                    ac6::nativemarker::source.prepare(simulated,*presented,f.device,f.queue);
                    left=simulated.eye(f,0,*presented);
                    if(corelook::mode && lookHold.photograph(mockFrames) && !capture.lookRaw(f,lookHold.index(mockFrames)))
                        LOGW("Seat look raw image failed");
                    if(left) record(0);
                }
                bool moving=motion && mockFrames==100;
                bool grab=submitted==1 || submitted==90 || moving;
                std::wstring prefix;
                if(grab){
                    prefix=moving?folder+L"moving-pair":folder+L"pair-"+std::to_wstring(submitted);
                    Dx12DumpBackbuffer(f.queue,f.backBuffer,(prefix+L"-L.ppm").c_str());
                }
                if(ReplayStereoSubmitSecondEye(f)){
                    if(burst) both=left && simulated.eye(f,1,*presented);
                    if(both) record(1);
                    if(grab) Dx12DumpBackbuffer(f.queue,f.backBuffer,(prefix+L"-R.ppm").c_str());
                    if(submitted==90){
                        HudFrame hud;
                        if(HudTakeFrame(hud)){
                            HudMirrorPanel(f);
                            Dx12DumpBackbuffer(f.queue,f.backBuffer,(prefix+L"-panel.ppm").c_str());
                            LOGI("mock UI %ux%u dual=%d",hud.width,hud.height,hud.texOverWhite!=nullptr);
                        } else LOGW("mock UI not captured");
                    }
                    ++submitted;
                }
            }
            if(burst){
                if(both && corelook::mode){
                    if(lookHold.photograph(mockFrames)){
                        const auto n=lookHold.index(mockFrames);
                        const auto place=corelook::garage(n);
                        const auto l=place.look;
                        const bool saved=capture.look(f,n,0) && capture.look(f,n,1);
                        LOGI("Seat look %02u yaw=%.0f pitch=%.0f eyes=%s frame=%u core=%s fade=%s saved=%d",n,l.yaw,l.pitch,place.name,
                             mockFrames,obs.coreExterior,obs.nearFade,int(saved));
                    }
                }else if(both && mockFrames>=captureStart)
                    for(int i=0;i<2;++i)
                        if(!capture.save(f,mockFrames-captureStart,i)) LOGW("Motion capture failed for eye %d",i);
                simulated.complete(f,mockFrames,both);
                if(both) record(2);
                if(const auto now=GetTickCount64();sessionRecord.frame(now)) recordState(sessionRecord,now,obs,4,armed,both,false,false,nullptr);
            }
            if(mockFrames<mockLimit){
                Tracking sample;
                sample.time=frames+1;
                sample.aspect=float(f.width)/f.height;
                sample.recenter=mockFrames==1;
                // Reproduce exactly the same trajectory three times. First
                // collect native L and native R, then both eyes via replay.
                // A readback on frame 100 corresponds to sample 99, 59, 19.
                unsigned step=motion && mockFrames<120?mockFrames%40:39;
                float t=motion?std::clamp((float(step)-1)/26.f,0.f,1.f):0.f;
                t=t*t*(3-2*t);
                Vec axis{.36f,.8f,.48f};
                float angle=.14f*t;
                Rot head{axis.x*std::sin(angle),axis.y*std::sin(angle),axis.z*std::sin(angle),std::cos(angle)};
                Vec centre=scale({.12f,.06f,-.08f},t);
                if(garage && mockFrames>=burstStart-1){
                    float phase=((mockFrames+1-burstStart)%MockHeadset::samples)*.034906585f;
                    float yaw=.33f*std::sin(phase);
                    head={0,std::sin(yaw),0,std::cos(yaw)};
                    centre={.105f*std::sin(phase),.045f*std::sin(phase*2),.075f*std::sin(phase*3)};
                    if(corelook::mode){const auto place=corelook::garage(lookHold.index(mockFrames+1));head=corelook::head(place.look);centre=place.eyes;}
                }
                for(int i=0;i<2;++i){
                    auto& eye=sample.eyes[i];
                    eye.pose.orientation=head;
                    float shift=(mockFrames>=40 && mockFrames<(motion?80u:75u))?.064f:0.f;
                    eye.pose.position=plus(centre,rotate(head,{(i?.032f:-.032f)+shift,0,0}));
                    eye.fov={-.91f,.91f,.76f,-.76f};
                    if(garage && mockFrames>=burstStart-1)
                        eye.fov=i?XrFovf{-.742f,.950f,.759f,-.933f}:XrFovf{-.959f,.735f,.769f,-.925f};
                }
                request(sample);
            } else LOGI("mock complete pairs=%u",submitted);
        }
        ReplayStereoPresentEnd(f);
        if(active && mockFrames<mockLimit){ HudNoteStereoFrame();HudNoteSubmitLive(); }
        HudOnPresent(sc);
        presented=nullptr;
        return;
    }
    bool complete=false;
    auto& armChannel=armtrace::armExchange();
    armtrace::Exchange::Ticket armTicket{};
    HudFrame liveHud{};
    if(presented && display->hudEnabled() && HudTakeFrame(liveHud)) display->instruments(liveHud);
    if(presented){
        if(viewmode::desktop() || ReplayStereoCanSubmit()){
            armTicket=armChannel.begin(*display,presented->time,tracePadReady);
            // An isolated original widget wins. Otherwise the lock marker is
            // placed from game memory at the target's own depth.
            const bool isolated=ac6::markerSources.prepare(*display,*presented,f.device,f.backBuffer,liveHud.tex,liveHud.texOverWhite) ||
                (display->hudEnabled() && ac6::nativemarker::source.prepare(*display,*presented,f.device,f.queue,compassPlane(*presented)));
            auto transfer=ac6::liveLock.take(*presented,f,liveHud,isolated);
            {
                const framecost::Scope cost{framecost::Gpu::eye};
                complete=display->copy(f,*presented,0,transfer?&transfer->packet:nullptr);
                framecost::cpu(framecost::Cpu::left);
                if(!viewmode::desktop()){
                    // Not submitted, the pair ends as in a film: ReplayStereoPresentEnd gives back what the frame has held.
                    const bool black=complete && display->outsideHidden() && darkeye::wanted(GetTickCount64());
                    if(static bool said=false;black!=said && !darkeye::own().turns){
                        said=black;
                        LOGI("Before the start: %s",black?"the monitor is black, the right eye has no picture of its own behind it":"both eyes have their picture");
                    }
                    if(darkeye::own().turns) framecost::variant=black;
                    // As the AC goes down its game resources can change even
                    // before the loading flag. Reuse the left game background
                    // under the dying panels; still draw both cabin views.
                    const bool shutdown=complete && display->shutdownBackdrop();
                    if(static bool sharing=false;sharing!=shutdown){
                        sharing=shutdown;
                        LOGI("Shutdown: sharing the game background=%d",int(sharing));
                    }
                    complete=complete && (black || shutdown || ReplayStereoSubmitSecondEye(f));
                    framecost::cpu(framecost::Cpu::replay);
                    complete=complete && display->copy(f,*presented,1);
                    framecost::cpu(framecost::Cpu::right);
                }
            }
        } else if(frames%300==1) LOGW("pair skipped: %s",ReplayStereoBlocker());
    }
    ReplayStereoPresentEnd(f);
    if(complete && display->hudEnabled()){
        const framecost::Scope cost{framecost::Gpu::hud};
        if(liveHud.valid && !display->copyHud(f,liveHud) && frames%300==1)
            LOGW("HUD copy unavailable");
    }
    framecost::cpu(framecost::Cpu::hud);
    const bool flat=seatPresentation.flat(GetTickCount64(),enabled,armed,
        obs.torsoRequired,picturePair.has_value(),pictureEye);
    // A flat panel can outlive a native stereo eye write after disarming.
    // Retire only the overlay ticket. Preserve the original flat decision.
    if(flat && obs.eyeWritten) GaragePresent::open(nullptr,0);
    showWindow(f,complete?presented:nullptr,(armed || (viewmode::desktop() && presented)) && !flat);
    display->talk(bare && permit && !sceneNow.loading && (view.flat==scene::Panel::none || sceneNow.cut));
    framecost::cpu(framecost::Cpu::hud);
    bool sent=GaragePresent::finish(*display,complete?presented:nullptr,flat?&f:nullptr);
    pairShown=secondEye=sent;
    framecost::cpu(framecost::Cpu::submit);
    followLook();
    if(const int button=display->optionPress();button>=0) display->tell(pressPad(button,ac6::coopnative::japanese(ac6::mem::process())));
    if(const int on=display->pitchPut();on>=0){
        changeSetting(options::PitchLock,on,true);
        display->tell(options::told(options::PitchLock,on,ac6::coopnative::japanese(ac6::mem::process())));
    }
    if(const int on=display->glassPut();on>=0){
        changeSetting(options::SeeThrough,on,true);
        display->tell(options::told(options::SeeThrough,on,ac6::coopnative::japanese(ac6::mem::process())));
    }
    for(int side=0;side<2;++side) if(const int stage=display->sensePut(side);stage>=0){
        const int row=side?options::SenseRight:options::SenseLeft,value=viewchoice::valueOf(stage);
        changeSetting(row,value,true);
        display->tell(options::told(row,value,ac6::coopnative::japanese(ac6::mem::process())));
    }
    auto pad=display->pad();
    levelAim(pad);
    deskMouse(pad);
    if(pad) enableGamePad();
    // One picture that is lost does not let go of what the hands hold: the last sample stays until it runs out by itself (0.1 s).
    // A flat picture is not lost: the game shows something else, and there everything is let go.
    const bool padLost=pad && !flat && !display->padStands(sent);
    if(const auto asked=display->scanRequest();sent && asked.live && asked.hand>=0) ac6::nativemarker::source.autoScan();   // only AUTO asks here
    ac6::nativemarker::source.allyTags(ac6::viewchoice::get(ac6::viewchoice::AllyTag)==1);      // the names over the friends' ACs
    if(!viewmode::desktop()) tapScan(sent && display->handsFollow()?display->scanRequest():ScanRequest{},display->padWanted());
    const bool padAccepted=viewmode::desktop()?watchGamePad(static_cast<HWND>(sc->get_hwnd()),sent?display->scanRequest():ScanRequest{},display->keyboard()):
        !padLost && publishPadChecked(display->padStands(sent) && pad?&*pad:nullptr,display->scanRequest(),
        display->padTrace(ac6::weaponhold::working()),display->questioned());
    // ARM TRACE off: the weapons are free at once. On, but refused for a lost frame: the hold runs out by itself.
    if(const auto traced=display->traceMask();!traced || padAccepted) ac6::weaponhold::want(traced!=0);
    armChannel.finish(*display,armTicket,sent && padAccepted);
    moveArms();
    if(sent) ++submitted;
    if(useHud){
        static ac6::hudstretch::Stretch stretch;
        switch(stretch.step(GetTickCount64(),sent,flat,viewmode::desktop() && !armed)){
        case ac6::hudstretch::Do::keep: HudNoteSubmitLive();HudNoteStereoFrame();break;
        case ac6::hudstretch::Do::leave: HudForgetStereoFrame();break;
        case ac6::hudstretch::Do::nothing: break;
        }
        HudOnPresent(sc);
    }
    presented=nullptr;
    followScene();
    trialQuestion();
    followQuestion();
    followReport();
    // The window has the game's own picture: on the monitor whenever nothing of ours went out, and in VR while no headset gets one
    // (gone, or asleep) - the pages would take the pad from the game there and be seen nowhere.
    static ULONGLONG sentAt{};
    if(sent) sentAt=GetTickCount64();
    if(!sent && (viewmode::desktop() || GetTickCount64()-sentAt>500)){
        const bool play=bare && permit && view.flat==scene::Panel::none && !sceneNow.loading;
        if(viewmode::desktop() && !viewmode::cockpit()) plainFriends(f,obs,play);
        display->pagesOnWindow(f,play && !sceneNow.cut);
        // The bug report has it as the picture of an eye, or of the flat screen: nothing else is drawn that it could keep.
        const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        reportRing.see(f.queue,f.backBuffer,D3D12_RESOURCE_STATE_PRESENT,play?hmdrecord::Shot::left:hmdrecord::Shot::menu,GetTickCount64(),ns);
    }
    bool trackingGap=false;
    framecost::cpu(framecost::Cpu::after);
    display->ahead(pictureMatched?pictureLine.ahead():0);
    display->look(!ac6::viewmode::cockpit(),ac6::coopnative::japanese(mem::process()));
    auto next=display->start(float(f.width)/f.height,&trackingGap);
    framecost::cpu(framecost::Cpu::begin);
    GaragePresent::open(display,!armed && !obs.eyeWritten && next && !next->cinema && !trackingGap && !seatPresentation.needsMount()?next->time:0);
    // A trace boundary suppresses pad() for one pair. Keep the next window open.
    armChannel.request(armed && next && !next->plain && !next->cinema && !next->riding?next->time:0);
    if(armed && next && !next->plain && !next->cinema && !next->riding) stageArms(next->time);
    if(pad && !display->pad()) publishPad(nullptr);
    // While the cabin has no power, before its start (BACKLOG 161) and after REBOOT, the player's own pad and keys rest as well, from
    // this picture on. Only while there is a cabin to be seen: who has taken the headset off, or stands in a menu of the game, has them.
    // The first seconds of a sortie are on the flat screen, with an AC that would answer already: they count.
    static ULONGLONG cabinAt{};
    const auto tick=GetTickCount64();
    if(next && !next->plain && !next->cinema) cabinAt=tick;
    const bool seated=tick-cabinAt<1000 && permit && (view.flat==scene::Panel::none || tick-sortieAt<15000) &&
                      sceneNow.known && !sceneNow.loading;
    // The squad is awaited (BACKLOG 203): the same, in every view, for an AC that has its power as well.
    const bool awaited=display->awaits() && permit && sceneNow.known && !sceneNow.loading && !sceneNow.paused && !sceneNow.cut;
    // The whole squad is down, and the host chooses (CoopAir): a guest has nothing to press, in no view, nor can he open the menu.
    const bool obeys=ac6::coopAir().obeys();
    const bool rests=awaited || obeys || (seated && display->powerless() && !bare && !sceneNow.paused && !sceneNow.cut),
               quiet=awaited || obeys || (seated && display->disarmed());
    const bool waits=rests && display->windowWaits();
    if(waits && menuinput::menuAsked()) display->showWindow();
    menuinput::rest(rests,waits || obeys);
    ac6::weaponhold::quiet(quiet);
    if(ac6::weaponhold::tend()){
        static unsigned gone=0;
        if(gone++<20) LOGW("Weapon hold: the game's own function was back in the slot, put in again (%u times)",gone);
    }
    if(static int told=0;told!=int(rests)+2*int(quiet)){
        told=int(rests)+2*int(quiet);
        static unsigned lines=0;
        const auto& s=ac6::weaponhold::state();
        if(lines++<200) LOGI("No power in the cabin: controls rest=%d weapons rest=%d asked=%llu stopped=%llu",rests,quiet,s.questions.load(),s.stopped.load());
    }
    const LONG stage=display->failed()?keeper.waiting()?5:-2:!next?1:sent?4:armed?3:2;
    status.set(stage);
    if(next) stageVitals(next->time,next->cinema);
    if(next) stageCoop(next->time);
    if(const auto& seen=display->handsKept;sessionRecord.wantsHands(seen.time) && seen.any())
        sessionRecord.hand(GetTickCount64(),seen.time,ac6::handline::columns,ac6::handline::line(seen));
    if(const auto now=GetTickCount64();sessionRecord.frame(now))
        recordState(sessionRecord,now,obs,int(stage),armed,sent,flat,next && next->cinema,pad?&*pad:nullptr);
    reportState(obs,int(stage),armed,sent,flat,next && next->cinema,pad?&*pad:nullptr);
    ac6::openMarkerWindow(ac6::markerSources,armed && next && !next->plain && !next->cinema && !next->riding && display->hudEnabled()?next->time:0);
    if(armed && next){
        next->recenter|=!wasArmed && !view.keepSeat;
        request(next,seatPresentation.needsMount());
        wasArmed=true;
    } else if(!armed){
        if(wasArmed) endMissionTracking();
        wasArmed=false;
    } else if(trackingGap) request({}); // Clear the predictor, keep the seat origin.
}
void finish(api::command_queue*,api::swapchain* sc){
    if(tracePasses){
        static ULONGLONG started=GetTickCount64();
        if(GetTickCount64()-started>120000) Sleep(200);
    }
    if(primary){
        static ac6::vram::Watch graphicsMemory;
        graphicsMemory.frame(GetTickCount64(),[]{
            LUID id{};ID3D12Device* device=nullptr;
            if(SUCCEEDED(primary->GetDevice(IID_PPV_ARGS(&device)))){ id=device->GetAdapterLuid();device->Release(); }
            return id;
        },folder,[](const char* line){LOGI("%s",line);});
    }
    if(inPresent){
        if(framecost::requested() && primary){
            ID3D12Device* device=nullptr;
            if(SUCCEEDED(primary->GetDevice(IID_PPV_ARGS(&device)))){
                framecost::meter.frame(device,primary,folder,[](const char* line){LOGI("Frame cost, ms median/95%%: %s",line);});
                device->Release();
            }
        }
        ReplayStereoPresentScope(false);
        inPresent=false;
        // Unattended benchmark only. Release GPU time while awaiting exit,
        // after replay has returned its fences. Never throttle the HMD.
        if(mock){
            static ULONGLONG start=GetTickCount64();
            static ULONGLONG completedAt=0;
            auto now=GetTickCount64();
            if(mockFrames==mockLimit && !completedAt) completedAt=now;
            static bool closing=false;
            if(garage && !closing && ((completedAt && now-completedAt>3500) || (!mockFrames && now-start>58000))){
                auto hwnd=static_cast<HWND>(sc->get_hwnd());
                DWORD owner=0;
                GetWindowThreadProcessId(hwnd,&owner);
                if(owner==GetCurrentProcessId()){
                    closing=true;
                    LOGI("Mock requesting normal shutdown: %s",completedAt?"finished":"startup timeout");
                    PostMessageW(hwnd,WM_CLOSE,0,0);
                }
            }
            if((completedAt && now-completedAt>3000) || (!mockFrames && !steady && now-start>120000))
                Sleep(200);
        }
    }
}
}

// Adapter for the pinned upstream replay and blit translation units. No ER
// executable offsets, patch tables, launcher, or gameplay code are loaded.
namespace ervr {
Config& Cfg(){static Config settings;return settings;}
bool GameERPlayerActive(){return active.load();}
bool GameERLoadingScreen(){return !active.load();}
bool GameERWorldDying(){return !active.load() || worldLeaves.load() || worldGoes(true);}
bool GameERForeignCamActive(){return false;}
bool PatchesLetterboxRemoved(){return false;}
bool StereoReplayVisible(){return active.load();}
bool GameERRenderCamera(float out[16],float* fov){
    if(!presented) return false;
    const auto& c=presented->eye[0].camera;
    const ac6::Vec row[]={c.right,c.up,c.forward,c.position};
    for(int i=0;i<4;++i){
        out[i*4]=row[i].x; out[i*4+1]=row[i].y;
        out[i*4+2]=row[i].z; out[i*4+3]=float(i==3);
    }
    if(fov) *fov=presented->verticalFov();
    return true;
}
bool GameERSecondEyeDelta(float out[3]){
    if(!presented) return false;
    auto delta=ac6::minus(presented->eye[1].camera.position,presented->eye[0].camera.position);
    out[0]=delta.x;out[1]=delta.y;out[2]=delta.z;
    return true;
}
}

// Keep pinned replay hooks and async dump workers mapped. No GPU waits on unload.
extern "C" __declspec(dllexport) void AddonUninit(HMODULE self, HMODULE host) {
    reshade::unregister_addon(self,host);
}
extern "C" __declspec(dllexport) const char* NAME="AC6VR";
extern "C" __declspec(dllexport) const char* DESCRIPTION="AC6 1.09 offline stereo developer build";
BOOL WINAPI DllMain(HINSTANCE self,DWORD reason,LPVOID){
    if(reason!=DLL_PROCESS_ATTACH) return TRUE;
    wchar_t path[1024]{}, mode[32]{};
    auto size=GetModuleFileNameW(nullptr,path,1024);
    if(!size || size>=1024 || !wcsrchr(path,L'\\') ||
       _wcsicmp(wcsrchr(path,L'\\')+1,L"armoredcore6.exe")!=0) return FALSE;
    auto len=GetEnvironmentVariableW(L"AC6VR_OFFLINE_PROFILE",mode,32);
    if(!len || len>=32) return FALSE;
    tracePasses=wcscmp(mode,L"passes")==0;
    wchar_t unattended[8]{};
    coreGarage=!wcscmp(mode,L"mock") && GetEnvironmentVariableW(L"AC6VR_CORE_GARAGE",unattended,8)==1 &&
        unattended[0]==L'1';
    coreInspect=coreGarage && GetEnvironmentVariableW(L"AC6VR_CORE_INSPECT",unattended,8)==1 &&
        unattended[0]==L'1';
    memoryHold=coreGarage && !coreInspect && GetEnvironmentVariableW(L"AC6VR_MEMORY_HOLD",unattended,8)==1 &&
        unattended[0]==L'1';
    if(memoryHold){
        wchar_t limit[8]{};
        const auto n=GetEnvironmentVariableW(L"AC6VR_HOLD_MINUTES",limit,8);
        holdMinutes=ac6::hold::minutes(limit,n<8?n:0);
    }
    if(GetEnvironmentVariableW(L"AC6VR_AC_TEST",unattended,8)==1 && unattended[0]==L'1'){
        if(!coreInspect || GetEnvironmentVariableW(L"AC6VR_GARAGE_TEST",unattended,8)!=1 ||
           unattended[0]!=L'1') return FALSE;
        acTest=true;
    }
    if(GetEnvironmentVariableW(L"AC6VR_AC_TEST_OPERATION",unattended,8)==1 && unattended[0]==L'1'){
        if(!acTest) return FALSE;
        acTestOperation=true;
        seatCalibration=GetEnvironmentVariableW(L"AC6VR_TEST_STATIC_SEAT",unattended,8)==1 &&
                        unattended[0]==L'1';
        movingSeat=GetEnvironmentVariableW(L"AC6VR_TEST_MOVING_SEAT",unattended,8)==1 &&
                   unattended[0]==L'1' && !GetEnvironmentVariableW(L"AC6VR_TEST_STATIC_SEAT",unattended,8);
        seatCalibration=seatCalibration || movingSeat;
        // This optional comparison never grants input. All existing OPERATION,
        // trainer, foreground, pad, time and lateral gates still apply.
        wchar_t native[32]{};
        const auto count=GetEnvironmentVariableW(L"AC6VR_TEST_NATIVE_STRAFE",native,32);
        if(count && !(count==1 && native[0]==L'0')){
            if(count!=1 || native[0]!=L'1' || !movingSeat ||
               GetEnvironmentVariableW(L"AC6VR_TEST_MOUNT_SEAT",native,32) ||
               GetEnvironmentVariableW(L"AC6VR_TEST_SEAT_HUD_TURN",native,32) ||
               GetEnvironmentVariableW(L"AC6VR_TEST_SEAT_HUD_MS",native,32)!=4 || wcscmp(native,L"5900") ||
               GetEnvironmentVariableW(L"AC6VR_HUD_DELTA",native,32)!=1 || native[0]!=L'2')return FALSE;
            const auto n=GetEnvironmentVariableW(L"AC6VR_TEST_STRAFE_AD",native,32);
            if(!n || n>=32 || (wcscmp(native,L"LEFT_RIGHT_ONLY") && wcscmp(native,L"PROBE_DEFAULT")))return FALSE;
            nativeStrafe=true;
        }
        // Deliberately separate from STATIC_SEAT, MOVING_SEAT, strafe and HUD capture.
        mountSeat=GetEnvironmentVariableW(L"AC6VR_TEST_MOUNT_SEAT",unattended,8)==1 &&
            unattended[0]==L'1' && !seatCalibration &&
            !GetEnvironmentVariableW(L"AC6VR_TEST_STATIC_SEAT",unattended,8) &&
            !GetEnvironmentVariableW(L"AC6VR_TEST_MOVING_SEAT",unattended,8) &&
            !GetEnvironmentVariableW(L"AC6VR_TEST_STRAFE_AD",unattended,8) &&
            !GetEnvironmentVariableW(L"AC6VR_TEST_SEAT_HUD_MS",unattended,8);
    }
    if(GetEnvironmentVariableW(L"AC6VR_AC_TEST_MANUAL",unattended,8)==1 && unattended[0]==L'1'){
        if(!acTest || acTestOperation) return FALSE;
        acTestManual=true;
    }
    traceCore=coreGarage || wcscmp(mode,L"core-log")==0;
    if(!traceCore && !tracePasses && wcscmp(mode,L"probe") && wcscmp(mode,L"replay") && wcscmp(mode,L"mock") && wcscmp(mode,L"motion")) return FALSE;
    if(GetModuleHandleW(L"EasyAntiCheat_EOS.dll") || GetModuleHandleW(L"EasyAntiCheat_x64.dll")) return FALSE;
    size=GetModuleFileNameW(self,path,1024);
    if(!size || size>=1024) return FALSE;
    folder=std::wstring(path).substr(0,std::wstring(path).find_last_of(L"\\/")+1);
    if(!reshade::register_addon(self)) return FALSE;
    HMODULE pinned{};
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
                           reinterpret_cast<LPCWSTR>(self),&pinned)) {
        reshade::unregister_addon(self);
        return FALSE;
    }
    ervr::LogInit(folder+L"AC6VR.log",ervr::LogLevel::Info);
    if(!ac6::crashnote::install(folder.c_str(),(folder+L"..\\..\\contents.json").c_str(),self)) LOGW("Crash note: a crash would not be written down (%lu)",GetLastError());
    if(acTestOperation && mountSeat){
        wchar_t height[8]{};
        SetLastError(ERROR_SUCCESS);
        const DWORD n=GetEnvironmentVariableW(L"AC6VR_TEST_MOUNT_HEIGHT_MM",height,8);
        const bool unset=!n && GetLastError()==ERROR_ENVVAR_NOT_FOUND;
        const auto mm=unset?trainingview::referenceHeight:
            n==4?trainingview::comparisonHeight({height,n}):0u;
        if(!mountTrial.configureHeight(mm)){
            mountSeat=false;
            LOGW("AC TEST mount disabled: invalid height");
        }else LOGI("AC TEST mount height_mm=%u",mountTrial.heightMm());
    }
    if(traceCore){
        reshade::register_event<reshade::addon_event::create_swapchain>(garageWindow);
        reshade::register_event<reshade::addon_event::set_fullscreen_state>(garageFullscreen);
        corelog::receiptEnabled=acTestOperation && (movingSeat || mountSeat);
        drawprobe::enabled.store(drawprobe::requested(acTestOperation,movingSeat,nativeStrafe,mountSeat),
                                 std::memory_order_relaxed);
        corelog::install();
        corelog::compareExterior=acTestOperation && seatCalibration && !nativeStrafe &&
            corevisibility::enabled && GetEnvironmentVariableW(L"AC6VR_TEST_HIDE_CORE",unattended,8)==1 &&
            unattended[0]==L'1';
        if(corelog::compareExterior) LOGI("AC TEST cockpit exterior comparison enabled");
        if(acTestOperation) passes::hudtrace::install([](uint64_t pipeline,unsigned reg,unsigned space){
            auto vs=corevs::lookup(pipeline);
            if(vs && !vs->truncated) for(auto& b:vs->buffers)
                if(b.reg==reg && b.space==space) return b.size;
            return 0u;
        }); // Observe the original bindings before the optional HUD redirector.
        if(acTestOperation){
            passes::hudtrace::contribution::setup();
            if(seatCalibration){
                passes::hudtrace::contribution::lockLayer::sink.store(collectCalibrationLayer);
                seatHud.setup(testDisplay,movingSeat);
                if(nativeStrafe){
                    actest::turn::enabled.store(true,std::memory_order_relaxed);
                    LOGI("AC TEST native strafe observe-only armMs=5900 cameraWrite=0");
                }
            }
        }
        if(acTest) testDisplay.setup(true);
        if(acTestOperation && !mountSeat && testEyes.setup(folder,simulated,sessionRecord,folder+L"cockpit.ac6mesh")){
            ervr::Cfg().iniPath=folder+L"AC6VR.ini";
            ervr::Cfg().vrStereoMode="replay";
            replay=MH_Initialize()==MH_OK;
            reshade::register_event<reshade::addon_event::init_device>(device);
            reshade::register_event<reshade::addon_event::init_resource>(resource);
            reshade::register_event<reshade::addon_event::destroy_resource>(destroyResource);
            reshade::register_event<reshade::addon_event::destroy_device>(destroyDevice);
            reshade::register_event<reshade::addon_event::finish_present>(finish);
        }
        garageHudMode=garagehud::configured(coreGarage,coreInspect,acTest,acTestOperation,acTestManual);
        if(garageHudMode==garagehud::Mode::Commands && garagehud::Commands::requested()){
            passes::hudtrace::garageDischarge=true;
            reshade::register_event<reshade::addon_event::dispatch>(passes::hudtrace::garageDispatch);
        }
        if(garageHudMode==garagehud::Mode::Dual) garageDual.setup();
        reshade::register_event<reshade::addon_event::present>(present);
        LOGI("Garage core comparison, background=%d VR disabled",coreGarage);
        if(memoryHold) LOGI("Memory hold mode, external close or %u min limit",holdMinutes);
        return TRUE;
    }
    replay=!tracePasses && wcscmp(mode,L"probe")!=0 && MH_Initialize()==MH_OK;
    motion=replay && !wcscmp(mode,L"motion");
    mock=motion || (replay && !wcscmp(mode,L"mock"));
    ervr::Cfg().iniPath=folder+L"AC6VR.ini";
    ervr::Cfg().vrStereoMode=replay?"replay":"off";
    wchar_t opt[8]{};
    garage=replay && GetEnvironmentVariableW(L"AC6VR_GARAGE_TEST",opt,8)==1 && opt[0]==L'1';
    if(garage && mock) mockLimit=MockHeadset::end;
    if(replay && GetEnvironmentVariableW(L"AC6VR_COCKPIT",opt,8)==1 && opt[0]==L'1')
        simulated.cabin=folder+L"cockpit.ac6mesh";
    requestHD=replay && GetEnvironmentVariableW(L"AC6VR_HD",opt,8)==1 && opt[0]==L'1';
    useHud=mock || (replay && GetEnvironmentVariableW(L"AC6VR_HUD",opt,8)==1 && opt[0]==L'1');
    ervr::Cfg().hudTarget="auto";
    ervr::Cfg().hudFirstDraw=1;
    ervr::Cfg().hudMirrorPanel=mock;
    if(useHud) ervr::HudRegisterEvents();
    if(replay){
        wchar_t fine[32]{};
        auto n=GetEnvironmentVariableW(L"AC6VR_FINE_PARTS",fine,32);
        if(n>0 && n<32){
            std::wstring pack(fine);
            if(pack==L"mod" || (pack.size()>5 && pack.size()<=25 && pack.starts_with(L"test-") &&
                pack.find_first_not_of(L"abcdefghijklmnopqrstuvwxyz0123456789",5)==std::wstring::npos)){
                try { ac6::finer::install(std::filesystem::path(folder)/L".."/L"hdtex"/pack/L"parts"); }
                catch(...){ LOGW("Fine parts: unable to register"); }
            }
        }
    }
    if(replay && (!mock || garage) && !viewmode::desktop()) reshade::register_event<reshade::addon_event::create_swapchain>(paceDisplay);
    reshade::register_event<reshade::addon_event::init_device>(device);
    if(!replay) reshade::register_event<reshade::addon_event::init_pipeline>(pipelineProbe);
    if(tracePasses) passes::install();
    reshade::register_event<reshade::addon_event::init_resource>(resource);
    reshade::register_event<reshade::addon_event::destroy_resource>(destroyResource);
    reshade::register_event<reshade::addon_event::destroy_device>(destroyDevice);
    reshade::register_event<reshade::addon_event::present>(present);
    reshade::register_event<reshade::addon_event::finish_present>(finish);
    LOGI("AC6VR registered");
    return TRUE;
}
