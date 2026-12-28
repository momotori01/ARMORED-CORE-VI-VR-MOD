#include "garage.hpp"
#include "ac_test_strafe.hpp"
#include "ac_test_strafe_qpc.hpp"
#include "ac_test_idle.hpp"
#include "garage_inspect.hpp"
#include "manual_menu.hpp"
#include "background_input.hpp"
#include "pad_plan.hpp"
#include "log.h"
#include <windows.h>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include <Xinput.h>
#include <MinHook.h>
#include <atomic>
#include <intrin.h>
#include <mutex>
#include <optional>
#include <thread>

namespace ac6 {
namespace {
std::atomic<bool> done{true};
std::mutex guard;
GarageSequence sequence;
ULONGLONG startTime;
using Sample=HRESULT(WINAPI*)(IDirectInputDevice8W*,DWORD,LPVOID);
Sample sample=nullptr;
using Acquire=HRESULT(WINAPI*)(IDirectInputDevice8W*);
Acquire acquire=nullptr;
bool mockOnly=false;
bool holdInput=false;
bool inspecting=false;
bool manualTest=false;
bool operationTest=false,trainerRead=false,trainerStopped=false;
unsigned trainerNext=1,operationConfirms=0;
constexpr unsigned trainerKeys[]={0,DIK_ESCAPE,DIK_DOWN,DIK_RETURN,DIK_RETURN,DIK_UP,
                                 DIK_RETURN,DIK_DOWN,DIK_RIGHT,DIK_RETURN,DIK_ESCAPE,DIK_ESCAPE};
static_assert(std::size(trainerKeys)==std::size(inspect::Trainer::steps));
std::atomic<menu::Sink> manualSink{};
HWND stepWindow{};
ULONGLONG stepUntil{};
unsigned stepCode{};
actest::Strafe lateral;
actest::StrafeQpc lateralTiming;
actest::StrafeStale staleTrace;
uint64_t strafeStamp() noexcept {
    LARGE_INTEGER q{};
    return QueryPerformanceCounter(&q) && q.QuadPart>0?uint64_t(q.QuadPart):0;
}
// Only once the input interval is closed. Never log from the poll callback.
void reportStrafeTiming(){
    if(!lateral.closed || !lateral.consumed)return;
    LARGE_INTEGER hz{};
    if(!QueryPerformanceFrequency(&hz) || hz.QuadPart<=0)return;
    lateralTiming.finish([&](unsigned phase,int direction,uint64_t begin,uint64_t end,uint64_t neutral){
        LOGI("Garage strafe qpc phase=%u direction=%d begin=%llu end=%llu neutral=%llu hz=%lld",
             phase,direction,begin,end,neutral,hz.QuadPart);
    });
}
// AC6VR_TEST_PAD_PLAN (pad_plan.hpp): played after a successful left/right
// trial. Protected by guard. Steps are recorded in poll and logged later by a
// reporter thread, never from the poll callback.
std::optional<padplan::Player> plan;
const char* planStop{};
size_t planSeen{SIZE_MAX};
struct PlanMark { size_t step; ULONGLONG at; };
PlanMark planMarks[padplan::maxSteps+1]{};
size_t planMarked{};
DWORD planPacket{};
bool planPadUsed{};
// Mouse steps (background runs only). isolateInput sets holdMouse before the
// game starts when the plan has any; startGarageTest takes sampleEarly over.
bool holdMouse{},sampleEarly{};
padplan::MouseFeed mouseFeed;
using PadRead=DWORD(WINAPI*)(DWORD,XINPUT_STATE*);
PadRead padRead=nullptr;
uintptr_t imageBegin{},imageEnd{};
DWORD idleStamp{};
// Protected by guard. Save only the first failed predicate, never physical
// inputs, handles, timestamps of user activity, or other window names.
const char* blockedBy{};
bool deniedDuringPoll{};
bool gate(bool allowed,const char* reason){
    if(!allowed && !blockedBy)blockedBy=reason;
    return allowed;
}
bool foreground(HWND expected){
    return background::focused(expected);
}
bool quiet(uint64_t now){
    // Behind other windows the physical devices never reach the game
    // (AC6VRBoot isolation), so the user's own activity is not an input here.
    if(background::active()) return true;
    LASTINPUTINFO input{sizeof(LASTINPUTINFO)};
    if(!gate(GetLastInputInfo(&input)!=FALSE,"idle-unavailable"))return false;
    if(const char* why=actest::idleDenial(DWORD(now),input.dwTime,idleStamp))
        return gate(false,why);
    idleStamp=input.dwTime;
    // Refuse even an idle XInput device. Do not record actual controller data.
    auto module=GetModuleHandleW(L"xinput9_1_0.dll");
    auto caps=module?reinterpret_cast<decltype(&XInputGetCapabilities)>(
        GetProcAddress(module,"XInputGetCapabilities")):nullptr;
    if(!gate(caps!=nullptr,"xinput-unavailable"))return false;
    XINPUT_CAPABILITIES state{};
    for(DWORD i=0;i<XUSER_MAX_COUNT;++i){
        const DWORD rc=caps(i,0,&state);
        if(!gate(rc==ERROR_DEVICE_NOT_CONNECTED,rc==ERROR_SUCCESS?"xinput-present":"xinput-error"))
            return false;
    }
    return true;
}
// While a pad step (or a later step of the same plan) is in effect: the plan's state.
bool planState(XINPUT_GAMEPAD& out){
    std::lock_guard lock(guard);
    if(!plan || !plan->started() || planStop || !planPadUsed) return false;
    const auto i=plan->at(GetTickCount64());
    if(i>=plan->plan().count) return false;
    const auto& step=plan->plan().steps[i];
    const auto pad=step.kind==padplan::Kind::pad?step.pad:padplan::Pad{};
    out={pad.buttons,pad.lt,pad.rt,pad.lx,pad.ly,pad.rx,pad.ry};
    return true;
}
// The same as a connected pad, for game-image callers only. Otherwise false.
bool scriptedPad(DWORD user,XINPUT_STATE* state,uintptr_t caller){
    if(user || !state || caller<imageBegin || caller>=imageEnd) return false;
    XINPUT_STATE s{};
    if(!planState(s.Gamepad)) return false;
    s.dwPacketNumber=++planPacket;
    *state=s;
    return true;
}
// A background run never acquires the physical mouse. The game's first mouse read then
// fails and it releases its mouse device for good (0x1429EA7CF). With mouse steps in
// the plan every read succeeds instead: a still mouse, or the step in effect.
bool scriptedMouse(DWORD size,void* data){
    if(!holdMouse || size!=sizeof(DIMOUSESTATE2) || !data) return false;
    DIMOUSESTATE2 state{};
    {
        std::lock_guard lock(guard);
        if(plan && plan->started() && !planStop){
            const auto i=plan->at(GetTickCount64());
            if(i<plan->plan().count && plan->plan().steps[i].kind==padplan::Kind::mouse){
                const auto& m=plan->plan().steps[i].mouse;
                LARGE_INTEGER q{},f{};
                QueryPerformanceCounter(&q);
                QueryPerformanceFrequency(&f);
                const auto c=mouseFeed.read(i,m,uint64_t(double(q.QuadPart)*1e6/double(f.QuadPart)));
                state.lX=c.x;
                state.lY=c.y;
                for(int b=0;b<3;++b) if(m.buttons>>b&1) state.rgbButtons[b]=0x80;
            }
        }
    }
    memcpy(data,&state,sizeof(state));
    return true;
}
DWORD WINAPI planPad(DWORD user,XINPUT_STATE* state){
    return scriptedPad(user,state,reinterpret_cast<uintptr_t>(_ReturnAddress()))?ERROR_SUCCESS:padRead(user,state);
}
void reportPlan(){
    std::lock_guard lock(guard);
    if(!plan) return;
    const auto& p=plan->plan();
    for(size_t m=0;m<planMarked;++m){
        const auto& mark=planMarks[m];
        if(mark.step<p.count){
            const auto& s=p.steps[mark.step];
            LOGI("AC TEST pad plan step %zu/%zu %s ms=%u keys=%u,%u btn=0x%04X lx=%d ly=%d rx=%d ry=%d lt=%u rt=%u at=%llu mouse=%d,%d,%u",
                 mark.step+1,p.count,padplan::name(s.kind),s.ms,s.keys[0],s.keys[1],s.pad.buttons,
                 s.pad.lx,s.pad.ly,s.pad.rx,s.pad.ry,s.pad.lt,s.pad.rt,mark.at,
                 s.mouse.dx,s.mouse.dy,s.mouse.buttons);
        }else LOGI("AC TEST pad plan finished at=%llu",mark.at);
    }
    if(planStop) LOGI("AC TEST pad plan stopped reason=%s after %zu step(s)",planStop,planMarked);
    else if(!planMarked || planMarks[planMarked-1].step<p.count)
        LOGI("AC TEST pad plan incomplete, %zu step(s) observed",planMarked);
}
// Under guard, from GarageStrafeTrial (never from poll).
void startPlan(){
    if(!plan || plan->started()) return;
    const auto& p=plan->plan();
    for(size_t i=0;i<p.count;++i) planPadUsed|=p.steps[i].kind==padplan::Kind::pad;
    bool mouse=false;
    for(size_t i=0;i<p.count;++i) mouse|=p.steps[i].kind==padplan::Kind::mouse;
    if(mouse && !holdMouse){
        planStop="mouse-hold";
        LOGW("AC TEST pad plan refused: mouse steps need a background run");
        return;
    }
    bool viaHold=false;
    if(planPadUsed && !padRead){
        auto module=GetModuleHandleW(L"xinput9_1_0.dll");
        auto fn=module?reinterpret_cast<void*>(GetProcAddress(module,"XInputGetState")):nullptr;
        const auto made=fn?MH_CreateHook(fn,reinterpret_cast<void*>(planPad),reinterpret_cast<void**>(&padRead)):MH_UNKNOWN;
        // Background runs: boot.cpp's memory hold already hooked XInputGetState
        // with this DLL's MinHook; its holdPadGet asks planPadState first.
        viaHold=made==MH_ERROR_ALREADY_CREATED;
        if(!viaHold && (made!=MH_OK || MH_EnableHook(fn)!=MH_OK)){
            planStop="pad-hook";
            LOGW("AC TEST pad plan refused: game-local pad unavailable (MinHook %d)",int(made));
            return;
        }
    }
    plan->start(GetTickCount64());
    LOGI("AC TEST pad plan started steps=%zu total=%u ms pad=%d via=%s background=%d",p.count,p.total,
         int(planPadUsed),planPadUsed?(viaHold?"memory-hold":"own-hook"):"none",int(background::active()));
    const DWORD wait=p.total+400;
    std::thread([wait]{Sleep(wait);reportPlan();}).detach();
}
// Under guard, from GarageStrafeTrial. The scripted input does not use the trial's
// result: the trial closes early in most runs (its own display and motion checks) and
// the add-on stops calling after the first refusal. So the plan starts on the call
// that finds the trial closed, if the rig is still in its reviewed state. A closed
// trial returns no more keys (Strafe::read).
void startPlanAfterTrial(bool open){
    if(!plan || plan->started()) return;
    if(open) startPlan();
    else LOGW("AC TEST pad plan refused: rig gate %s",blockedBy?blockedBy:"closed");
}
// Under guard, from poll: keyboard keys of the current step, focus and idle
// rechecked at every read. No logging here.
void playPlan(void* data,HRESULT result){
    if(planStop) return;
    const auto now=GetTickCount64();
    const bool focus=stepWindow && foreground(stepWindow);
    if(!focus || !quiet(now)){
        planStop=focus?"plan-idle":"plan-focus";
        return;
    }
    const auto i=plan->at(now);
    if(i!=planSeen){
        planSeen=i;
        if(planMarked<std::size(planMarks)) planMarks[planMarked++]={i,now};
    }
    if(i>=plan->plan().count || result!=DI_OK) return;
    const auto& step=plan->plan().steps[i];
    for(auto k:step.keys) if(k) static_cast<BYTE*>(data)[k]=0x80;  // key steps, and mouse steps with keys=
}
HRESULT WINAPI acquireMock(IDirectInputDevice8W* device){
    // A background garage run needs only the synthetic keyboard. Do not
    // acquire the physical keyboard away from the foreground application.
    DIDEVICEINSTANCEW info{};
    info.dwSize=sizeof(info);
    if(SUCCEEDED(device->GetDeviceInfo(&info)) && GET_DIDEVICE_TYPE(info.dwDevType)==DI8DEVTYPE_KEYBOARD)
        return DI_OK;
    // A memory hold believes it is in front: never acquire a physical mouse
    // or controller either.
    if(holdInput) return DIERR_OTHERAPPHASPRIO;
    return acquire(device);
}
std::mutex hooking;
bool acquireHooked=false;
void hookAcquire(IDirectInputDevice8W* keyboard){
    std::lock_guard lock(hooking);
    if(acquireHooked) return;
    void* a=(*reinterpret_cast<void***>(keyboard))[7];
    if(MH_CreateHook(a,reinterpret_cast<void*>(acquireMock),reinterpret_cast<void**>(&acquire))==MH_OK &&
       MH_EnableHook(a)==MH_OK){
        acquireHooked=true;
        LOGI("Garage mock using synthetic keyboard acquisition");
    }
}
HRESULT WINAPI poll(IDirectInputDevice8W* device,DWORD size,LPVOID data){
    if(scriptedMouse(size,data)) return DI_OK;
    if(size!=256 || !data || (done.load() && !mockOnly)) return sample(device,size,data);
    auto idle=[&]()->HRESULT {
        if(!mockOnly) return sample(device,size,data);
        memset(data,0,size);
        return DI_OK;
    };
    if(done.load() && !inspecting) return idle();
    std::unique_lock lock(guard);
    if(done.load()){
        if(manualTest){
            lock.unlock();
            auto result=sample(device,size,data);
            auto sink=manualSink.load();
            if(sink && foreground(nullptr)){
                DIDEVICEINSTANCEW info{};
                info.dwSize=sizeof(info);
                if(SUCCEEDED(device->GetDeviceInfo(&info)) &&
                   GET_DIDEVICE_TYPE(info.dwDevType)==DI8DEVTYPE_KEYBOARD){
                    if(result!=DI_OK){sink(menu::directFailed);return result;}
                    const auto* keys=static_cast<const BYTE*>(data);
                    unsigned actions=0;
                    if(keys[DIK_RETURN]&0x80) actions|=menu::Confirm;
                    if(keys[DIK_ESCAPE]&0x80) actions|=menu::Back;
                    if(keys[DIK_UP]&0x80) actions|=menu::Up;
                    if(keys[DIK_DOWN]&0x80) actions|=menu::Down;
                    if(keys[DIK_LEFT]&0x80) actions|=menu::Left;
                    if(keys[DIK_RIGHT]&0x80) actions|=menu::Right;
                    sink(actions);
                }
            }
            return result;
        }
        HRESULT result=idle();
        if(lateral.start){
            if(lateral.closed){
                if(plan && plan->started()) playPlan(data,result);
                return result;
            }
            const auto entered=lateral.last?strafeStamp():0;
            const auto now=GetTickCount64();
            DIDEVICEINSTANCEW info{};
            info.dwSize=sizeof(info);
            const bool valid=gate(operationTest && mockOnly && !stepCode && !trainerStopped,"poll-stage") &&
                gate(stepWindow && foreground(stepWindow),"poll-focus") && quiet(now) &&
                gate(SUCCEEDED(device->GetDeviceInfo(&info)) &&
                     GET_DIDEVICE_TYPE(info.dwDevType)==DI8DEVTYPE_KEYBOARD,"keyboard-type");
            const auto checked=entered?strafeStamp():0;
            const int x=lateral.read(GetTickCount64(),valid && gate(foreground(stepWindow),"poll-focus"));
            if(lateral.closed){
                deniedDuringPoll=true;
                if(!blockedBy){
                    blockedBy="poll-stale";
                    staleTrace.stop(entered,checked,strafeStamp());
                }
            }
            if(x)static_cast<BYTE*>(data)[x<0?DIK_A:DIK_D]=0x80;
            if(mockOnly && operationTest && result==DI_OK && !lateral.closed)
                lateralTiming.observe(lateral.consumed,x,[]() -> uint64_t {
                    LARGE_INTEGER q{};
                    return QueryPerformanceCounter(&q) && q.QuadPart>0?uint64_t(q.QuadPart):0;
                });
            return result;
        }
        if(trainerNext>1 && stepCode){
            DIDEVICEINSTANCEW info{};
            info.dwSize=sizeof(info);
            if(!foreground(stepWindow) || FAILED(device->GetDeviceInfo(&info)) ||
               GET_DIDEVICE_TYPE(info.dwDevType)!=DI8DEVTYPE_KEYBOARD){
                trainerStopped=true;stepCode=0;return result;
            }
            if(GetTickCount64()>=stepUntil){
                if(!trainerRead) trainerStopped=true;
                stepCode=0;
                return result;
            }
            static_cast<BYTE*>(data)[stepCode]=0x80;
            trainerRead=true;
            return result;
        }
        if(inspecting && stepCode && stepWindow && GetTickCount64()<stepUntil && foreground(stepWindow))
            static_cast<BYTE*>(data)[stepCode]=0x80;
        else stepCode=0;
        return result;
    }
    if(inspecting && !foreground(nullptr)) return idle();
    auto before=sequence.pulses;
    bool confirm=sequence.tick(GetTickCount64()-startTime,false,false);
    if(sequence.stopped){
        done=true;
        LOGI("garage test timeout after %u confirmations",sequence.pulses);
        lock.unlock();
        return idle();
    }
    // Only supply the game's own DirectInput buffer. No system key events,
    // keyboard polling or input forwarding from other windows.
    memset(data,0,size);
    if(confirm) static_cast<BYTE*>(data)[DIK_RETURN]=0x80;
    if(before!=sequence.pulses) LOGI("garage test confirm %u",sequence.pulses);
    return DI_OK;
}
}
void startGarageTest(){
    // Obtain the keyboard method from an unacquired DirectInput device.
    IDirectInput8W* api=nullptr;
    if(FAILED(DirectInput8Create(GetModuleHandleW(nullptr),DIRECTINPUT_VERSION,
            IID_IDirectInput8W,reinterpret_cast<void**>(&api),nullptr))) return;
    IDirectInputDevice8W* keyboard=nullptr;
    HRESULT hr=api->CreateDevice(GUID_SysKeyboard,&keyboard,nullptr);
    if(SUCCEEDED(hr)){
        wchar_t mode[32]{};
        mockOnly=GetEnvironmentVariableW(L"AC6VR_OFFLINE_PROFILE",mode,32) &&
                 (!wcscmp(mode,L"motion") || !wcscmp(mode,L"mock"));
        wchar_t modeFlag[4]{};
        sequence.coreMenu=mockOnly && GetEnvironmentVariableW(L"AC6VR_CORE_GARAGE",modeFlag,4)==1 &&
                          modeFlag[0]=='1';
        inspecting=sequence.coreMenu && GetEnvironmentVariableW(L"AC6VR_CORE_INSPECT",modeFlag,4)==1 &&
                   modeFlag[0]=='1';
        manualTest=inspecting && GetEnvironmentVariableW(L"AC6VR_AC_TEST_MANUAL",modeFlag,4)==1 &&
                   modeFlag[0]=='1' && GetEnvironmentVariableW(L"AC6VR_AC_TEST",modeFlag,4)==1 &&
                   modeFlag[0]=='1';
        operationTest=inspecting && !manualTest &&
            GetEnvironmentVariableW(L"AC6VR_AC_TEST",modeFlag,4)==1 && modeFlag[0]=='1' &&
            GetEnvironmentVariableW(L"AC6VR_AC_TEST_OPERATION",modeFlag,4)==1 && modeFlag[0]=='1';
        if(operationTest){
            const auto image=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
            const auto nt=reinterpret_cast<const IMAGE_NT_HEADERS*>(
                image+reinterpret_cast<const IMAGE_DOS_HEADER*>(image)->e_lfanew);
            imageBegin=image;
            imageEnd=image+nt->OptionalHeader.SizeOfImage;
            static wchar_t text[2048]{};
            const auto n=GetEnvironmentVariableW(L"AC6VR_TEST_PAD_PLAN",text,2048);
            if(n && n<2048){
                char narrow[2048]{};
                bool ascii=true;
                for(DWORD c=0;c<n;++c){ascii&=text[c]<128;narrow[c]=char(text[c]);}
                const auto parsed=ascii?padplan::parse(std::string_view(narrow,n)):std::nullopt;
                if(parsed){
                    plan.emplace(*parsed);
                    LOGI("AC TEST pad plan ready steps=%zu total=%u ms, after the left/right trial",
                         parsed->count,parsed->total);
                }else LOGW("AC TEST pad plan refused: invalid AC6VR_TEST_PAD_PLAN");
            }else if(n) LOGW("AC TEST pad plan refused: too long");
        }
        void* p=(*reinterpret_cast<void***>(keyboard))[9]; // GetDeviceState
        const bool early=sampleEarly;
        sampleEarly=false;
        if(early || (MH_CreateHook(p,reinterpret_cast<void*>(poll),reinterpret_cast<void**>(&sample))==MH_OK &&
           MH_EnableHook(p)==MH_OK)){
            startTime=GetTickCount64();
            done=false;
            LOGI("Garage keyboard simulation ready, maximum %u confirms",GarageSequence::limit);
            if(mockOnly && !manualTest) hookAcquire(keyboard);
        }else LOGW("Garage keyboard method unavailable");
        keyboard->Release();
    }
    api->Release();
}
void isolateInput(){
    holdInput=true;
    IDirectInput8W* api=nullptr;
    if(SUCCEEDED(DirectInput8Create(GetModuleHandleW(nullptr),DIRECTINPUT_VERSION,
            IID_IDirectInput8W,reinterpret_cast<void**>(&api),nullptr))){
        IDirectInputDevice8W* keyboard=nullptr;
        if(SUCCEEDED(api->CreateDevice(GUID_SysKeyboard,&keyboard,nullptr))){
            hookAcquire(keyboard);
            static wchar_t text[2048]{};
            const auto n=GetEnvironmentVariableW(L"AC6VR_TEST_PAD_PLAN",text,2048);
            if(n && n<2048 && wcsstr(text,L"mouse:")){
                void* p=(*reinterpret_cast<void***>(keyboard))[9]; // GetDeviceState
                holdMouse=sampleEarly=
                    MH_CreateHook(p,reinterpret_cast<void*>(poll),reinterpret_cast<void**>(&sample))==MH_OK &&
                    MH_EnableHook(p)==MH_OK;
                LOGI("Memory hold: scripted mouse for the pad plan=%d",int(holdMouse));
            }
            keyboard->Release();
        }
        api->Release();
    }
    LOGI("Memory hold: physical keyboard, mouse and controllers not acquired=%d",int(acquireHooked));
}
void garageReady(bool allow){
    if(allow){startGarageTest();return;}
    std::lock_guard lock(guard);
    stepCode=0;
    if(lateral.start)lateral.stop();
    reportStrafeTiming();
    if(trainerNext>1) trainerStopped=true;
    if(!done.exchange(true)) LOGI("garage test confirms stopped on camera after %u",sequence.pulses);
}
// boot.cpp's memory-hold XInputGetState asks this first (AC TEST pad plan).
bool planPadState(unsigned user,void* state,uintptr_t caller){
    return scriptedPad(user,static_cast<XINPUT_STATE*>(state),caller);
}
// AC6 does not read XInput. The add-on takes the plan's pad from here and gives it to the
// game the way it gives the VR pad (publishPlanPad in pad.cpp).
extern "C" __declspec(dllexport) bool GaragePlanPad(XINPUT_GAMEPAD* pad){return pad && planState(*pad);}
extern "C" __declspec(dllexport) bool GarageManualMenu(menu::Sink sink){
    if(!manualTest || !done.load()) return false;
    manualSink.store(sink);
    return true;
}
// The add-on has checked a single reviewed menu region. No desktop input.
extern "C" __declspec(dllexport) BOOL GarageInspectStep(HWND hwnd,unsigned action){
    constexpr unsigned codes[]={0,DIK_UP,DIK_DOWN,DIK_LEFT,DIK_RIGHT,DIK_RETURN,DIK_RETURN,DIK_RETURN};
    std::lock_guard lock(guard);
    auto now=GetTickCount64();
    if(manualTest || !inspecting || !done || !hwnd || !foreground(hwnd) || !action ||
       now<stepUntil || trainerStopped) return FALSE;
    if(action>=inspect::Trainer::base){
        if(!operationTest || operationConfirms!=2 || stepWindow!=hwnd || stepCode ||
           trainerNext>=std::size(trainerKeys) || action!=inspect::Trainer::base+trainerNext ||
           (trainerNext>1 && !trainerRead)) return FALSE;
        stepCode=trainerKeys[trainerNext++];
        trainerRead=false;
        stepUntil=now+85;
        return TRUE;
    }
    if(trainerNext>1 || action>=std::size(codes)) return FALSE;
    if(operationTest && action==unsigned(inspect::Key::Assembly)) ++operationConfirms;
    stepWindow=hwnd;
    stepUntil=now+85;
    stepCode=codes[action];
    return TRUE;
}
// Called only by the matching AC TEST add-on after the trainer sequence.
extern "C" __declspec(dllexport) int GarageStrafeTrial(HWND hwnd,uint64_t now,uint64_t elapsed,
        unsigned frame,unsigned model,bool valid,bool spawn,float cameraX,float seatX){
    std::lock_guard lock(guard);
    auto refused=[](){
        static bool reported=false;
        if(!reported){
            reported=true;
            LOGI("Garage strafe denied reason=%s check=%s",blockedBy?blockedBy:"motion-gate",
                 deniedDuringPoll?"poll":"trial");
            LARGE_INTEGER hz{};
            if(staleTrace.closed && QueryPerformanceFrequency(&hz) && hz.QuadPart>0)
                LOGI("Garage stale boundary frame=%u updated=%llu begin=%llu checked=%llu closed=%llu hz=%lld",
                     staleTrace.frame,staleTrace.updated,staleTrace.begin,staleTrace.checked,staleTrace.closed,hz.QuadPart);
        }
        return -1;
    };
    if(lateral.closed)reportStrafeTiming();
    if(lateral.closed){
        // Closed by the key poll since the last call.
        startPlanAfterTrial(operationTest && mockOnly && inspecting && !manualTest && done &&
            !trainerStopped && operationConfirms==2 && trainerNext==std::size(trainerKeys) &&
            trainerRead && !stepCode && now>=stepUntil && hwnd && hwnd==stepWindow &&
            foreground(hwnd) && quiet(now));
        return refused();
    }
    wchar_t flag[32]{};
    const auto n=GetEnvironmentVariableW(L"AC6VR_TEST_STRAFE_AD",flag,32);
    const bool allowed=gate(n && n<32 &&
        (!wcscmp(flag,L"LEFT_RIGHT_ONLY") || !wcscmp(flag,L"PROBE_DEFAULT")) && mockOnly &&
        GetEnvironmentVariableW(L"AC6VR_TEST_MOVING_SEAT",flag,32)==1 && flag[0]==L'1' &&
        !GetEnvironmentVariableW(L"AC6VR_TEST_STATIC_SEAT",flag,32) &&
        inspecting && operationTest && !manualTest,"mode") &&
        gate(done && !trainerStopped,"trainer-stopped") &&
        gate(operationConfirms==2 && trainerNext==std::size(trainerKeys),"sequence") &&
        gate(trainerRead,"resume-not-read") && gate(!stepCode && now>=stepUntil,"key-active") &&
        gate(hwnd && hwnd==stepWindow,"window") && gate(foreground(hwnd),"focus") && quiet(now);
    lateral.update(now,elapsed,frame,model,valid && allowed,spawn,cameraX,seatX);
    if(!lateral.closed && lateral.frame==frame && lateral.last==now)
        staleTrace.update(frame,strafeStamp());
    if(lateral.closed)reportStrafeTiming();
    if(lateral.closed && lateral.consumed==15 && elapsed>=7950){
        startPlan();
        return 15;
    }
    if(lateral.closed){
        startPlanAfterTrial(allowed);
        return refused();
    }
    return int(lateral.consumed);
}
}
