#include "pad_delivery.hpp"
#include "pad_pilot.hpp"
#include "ac_test_button.hpp"
#include "manual_trace.hpp"
#include "menu_input.hpp"
#include "steam_priority.hpp"
#include "view_mode.hpp"
#include "background_input.hpp"
#include "steam_route.hpp"
#include "weapon_hold.hpp"
#include "test_drive.hpp"
#include "desktop_keys.hpp"
#include "desktop_scan.hpp"
#include "log.h"
#include <MinHook.h>
#include <cstdio>
#include <mutex>
#include <atomic>
#include <intrin.h>

namespace ac6 {
namespace {
using Read=DWORD(WINAPI*)(DWORD,XINPUT_STATE*);
Read original[2]{};
std::mutex guard;
SwitchPulse overlay;
PadDelivery delivery;
inspect::TestButton testButton;
HWND testWindow{};
// Counts only. Never log controller values, caller addresses or window names.
bool diagnoseTest{};
std::atomic<unsigned> filtered{};
unsigned reads{},disconnected{},failed{},atRequest{},filteredAtRequest{};
ULONGLONG lastRead{};
bool reported{};
void reportLocked(){
    if(!testWindow || reported) return;
    auto now=GetTickCount64();
    testButton.expire(now);
    if(testButton.phase!=inspect::TestButton::Rejected &&
       testButton.phase!=inspect::TestButton::Released) return;
    LOGI("AC TEST pad outcome=%s dt=%llu eligible=%u filtered=%u disconnectedTotal=%u errorsTotal=%u",
         testButton.outcome,now-testButton.requested,reads-atRequest,
         filtered.load(std::memory_order_relaxed)-filteredAtRequest,disconnected,failed);
    reported=true;
}
bool installed=false;
uintptr_t gameStart{},gameEnd{};
ULONGLONG steamRead{}; // the game's last poll through Steam Input
std::atomic<ULONGLONG> answered{};    // the last poll that got an answer
std::atomic<bool> anyDown{};        // a button or a trigger of it
XINPUT_GAMEPAD whole{};             // and all of it, under the lock
std::atomic<int> held{};            // its buttons, and its triggers from bit 16
std::atomic<int> sideways_{};       // its left (1) and right (2)
std::atomic<ULONGLONG> sidesUntil{}; // a list of this MOD has left and right until then
unsigned steamPolls{},steamMixed{};

bool gameFocused(){
    // AC6VR_BACKGROUND=1: AC6VRBoot answers the game's focus questions and
    // isolates the physical pad; the game-local pad is the only input.
    if(background::active()) return true;
    DWORD owner=0;
    GetWindowThreadProcessId(GetForegroundWindow(),&owner);
    return owner==GetCurrentProcessId();
}

// One poll of the game, under the lock. True: it gets the changed sample.
bool adjust(XINPUT_STATE& sample,bool connected){
    const auto now=GetTickCount64();
    if(testWindow){
        delivery.reset();
        if(!testButton.read(sample,now,background::focused(testWindow) && gameFocused())) return false;
        LOGI("AC TEST pad RB=%d",sample.Gamepad.wButtons!=0);
        return true;
    }
    return delivery.read(overlay,sample,now,gameFocused(),connected);
}
void given(const XINPUT_GAMEPAD& p){
    whole=p;
    const int pulled=(p.bLeftTrigger>XINPUT_GAMEPAD_TRIGGER_THRESHOLD?1:0)|(p.bRightTrigger>XINPUT_GAMEPAD_TRIGGER_THRESHOLD?2:0);
    held=int(p.wButtons)|pulled<<16;
    const auto s=sidesOf(p);
    sideways_=(s.left?1:0)|(s.right?2:0);
    anyDown=p.wButtons!=0 || pulled!=0;
    answered=GetTickCount64();
}
bool touched(const XINPUT_GAMEPAD& p){
    const auto pushed=[](SHORT v){return v>8000 || v<-8000;};
    return p.wButtons || p.bLeftTrigger>XINPUT_GAMEPAD_TRIGGER_THRESHOLD || p.bRightTrigger>XINPUT_GAMEPAD_TRIGGER_THRESHOLD ||
           pushed(p.sThumbLX) || pushed(p.sThumbLY) || pushed(p.sThumbRX) || pushed(p.sThumbRY);
}
PadPilot pilot;
std::optional<XINPUT_GAMEPAD> testOwn;  // testdrive::own(), under the lock
// AC6 itself reads pads only here (steam_pad.hpp). Never calls Steam: that was done before.
bool steamPad(void*,XINPUT_STATE& state,bool connected){
    std::lock_guard lock(guard);
    steamRead=GetTickCount64();
    ++steamPolls;
    if(testOwn){state.Gamepad=*testOwn;connected=true;}     // from here on as a real one
    if(diagnoseTest){
        ++reads;lastRead=steamRead;
        if(!connected) ++disconnected;
    }
    const bool moved=connected && touched(state.Gamepad);
    const auto own=state.Gamepad;
    const bool changed=adjust(state,connected);
    // A gamepad that only lies there does not take the vibration from the hands, either.
    if(moved && !overlay.handsTurn()) haptics::wish.padUsed(haptics::clock());
    pilot.step(connected,own,overlay.handsTurn(),steamRead);
    if(static bool was;was!=overlay.handsTurn()){
        was=!was;
        static unsigned lines;
        if(lines<200){++lines;LOGI("Pad in use: %s (controller connected=%d)",was?"the hands":"the gamepad",connected);}
    }
    if(!changed && !connected) state.Gamepad={};
    given(state.Gamepad);
    const bool tapped=connected && desktop::scanTap().pad(state.Gamepad,state.dwPacketNumber,steamRead);
    // A page of this MOD over the pause menu keeps the whole pad for itself, a list over the garage left and right.
    const bool page=menuinput::pad(state.Gamepad) && connected;
    const bool sides=(changed || connected) && GetTickCount64()<sidesUntil.load() && withoutSides(state.Gamepad);
    static bool started;
    if(const bool down=(state.Gamepad.wButtons&XINPUT_GAMEPAD_START)!=0;std::exchange(started,down)!=down && down) if(const auto tell=onStart.load()) tell();
    if(!page && !changed) return sides || tapped || testOwn;
    if(!steamMixed++) LOGI("AC6 Steam Input answers carry the game-local pad (controller connected=%d)",connected);
    return true;
}
// Once, as soon as Steam has named the 18 actions for a real controller.
void tellNumbers(){
    static bool told;
    if(told) return;
    const auto n=steampad::Route::numbers();
    if(!n.all) return;
    told=true;
    char text[256]{};
    int at=0;
    for(unsigned i=0;i<steampad::actionCount && at<int(sizeof text)-24;++i)
        at+=std::snprintf(text+at,sizeof(text)-size_t(at),"%s%llu",i==steampad::buttons.size()?" | ":i?" ":"",static_cast<unsigned long long>(n.of[i]));
    LOGI("Steam Input numbers: buttons and sticks %s, the same number twice=%u",text,n.shared);
}
// Present only. Steam's interface is looked up in the game's own connection, never made.
void attachSteam(){
    using steampad::Route;
    static ULONGLONG next{};
    static auto said=Route::Result::nothing;
    const auto now=GetTickCount64();
    if(now<next || !gameStart) return;
    next=now+1000;
    static int32_t (*pipe)(){};
    static void* (*input)(){};
    if(!input){
        auto m=GetModuleHandleW(L"steam_api64.dll");
        if(!m) return;
        pipe=reinterpret_cast<decltype(pipe)>(GetProcAddress(m,"SteamAPI_GetHSteamPipe"));
        input=reinterpret_cast<decltype(input)>(GetProcAddress(m,"SteamAPI_SteamInput_v006"));
    }
    if(!pipe || !input || pipe()<=0) return;
    const auto result=Route::attach(input(),gameStart,gameEnd,steamPad,nullptr);
    if(result==Route::Result::attached || result==Route::Result::ready){installed=true;tellNumbers();}
    if(result==said || result==Route::Result::ready) return;
    said=result;
    if(result==Route::Result::attached) LOGI("Game-local pad is in the game's Steam Input");
    if(result==Route::Result::refused) LOGW("Game-local pad cannot reach the game: unexpected Steam Input interface");
}
template<int slot>
DWORD WINAPI readPad(DWORD user,XINPUT_STATE* state){
    DWORD result=original[slot](user,state);
    auto caller=reinterpret_cast<uintptr_t>(_ReturnAddress());
    if(user || !state || caller<gameStart || caller>=gameEnd){
        if(menu::trace.manual) menu::trace.rejectedPad(user!=0,!state);
        if(diagnoseTest) filtered.fetch_add(1,std::memory_order_relaxed);
        return result;
    }
    if(menu::trace.manual){
        menu::trace.pad(result,state);
        return result; // The manual session never substitutes or merges input.
    }
    std::lock_guard lock(guard);
    if(diagnoseTest){
        ++reads;lastRead=GetTickCount64();
        if(result==ERROR_DEVICE_NOT_CONNECTED) ++disconnected;
    }
    if(result!=ERROR_SUCCESS && result!=ERROR_DEVICE_NOT_CONNECTED){
        if(diagnoseTest) ++failed;
        testButton.cancel("state-error");
        overlay.cancel();
        delivery.reset();
        return result;
    }
    // One route at a time: every poll counts for the pulses and the release guards.
    if(steamRead && GetTickCount64()-steamRead<1000) return result;
    XINPUT_STATE sample=result==ERROR_SUCCESS?*state:XINPUT_STATE{};
    const bool changed=adjust(sample,result==ERROR_SUCCESS);
    if(!(menuinput::pad(sample.Gamepad) && result==ERROR_SUCCESS) && !changed) return result;
    *state=sample;
    static bool first=true;
    if(first){LOGI("AC6 game-local pad returned an adjusted state via slot %d",slot);first=false;}
    return ERROR_SUCCESS;
}
}
void enableGamePad(bool diagnostic){
    if(installed) return;
    diagnoseTest=diagnostic;
    auto base=reinterpret_cast<const BYTE*>(GetModuleHandleW(nullptr));
    auto nt=reinterpret_cast<const IMAGE_NT_HEADERS*>(base+reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    gameStart=reinterpret_cast<uintptr_t>(base);
    gameEnd=gameStart+nt->OptionalHeader.SizeOfImage;
    const wchar_t* names[]={L"xinput9_1_0.dll",L"xinput1_4.dll"};
    Read handlers[]={readPad<0>,readPad<1>};
    for(int i=0;i<2;++i){
        auto m=GetModuleHandleW(names[i]);
        auto fn=m?reinterpret_cast<void*>(GetProcAddress(m,"XInputGetState")):nullptr;
        const bool bound=fn && MH_CreateHook(fn,reinterpret_cast<void*>(handlers[i]),reinterpret_cast<void**>(&original[i]))==MH_OK &&
                         MH_EnableHook(fn)==MH_OK;
        if(bound) installed=true;
        if(menu::trace.manual) LOGI("Manual XInput module=%ls loaded=%d export=%d bound=%d",names[i],m!=nullptr,fn!=nullptr,bound);
    }
    LOGI("Game-local VR pad available=%d",installed);
}
bool requestAcTest(HWND w){
    if(menu::trace.manual) return false;
    std::lock_guard lock(guard);
    if(!installed || !w || !background::focused(w) || !gameFocused() ||
       !testButton.arm(GetTickCount64())) return false;
    testWindow=w;
    atRequest=reads;
    filteredAtRequest=filtered.load(std::memory_order_relaxed);
    LOGI("AC TEST pad baseline eligible=%u filtered=%u disconnected=%u errors=%u lastAgeMs=%lld",
         reads,filteredAtRequest,disconnected,failed,
         reads?static_cast<long long>(testButton.requested-lastRead):-1ll);
    return true;
}
void reportAcTest(){
    std::lock_guard lock(guard);
    reportLocked();
}
bool acTestReleased(){
    std::lock_guard lock(guard);
    return testButton.phase==inspect::TestButton::Released;
}
void cancelAcTest(){
    std::lock_guard lock(guard);
    testButton.cancel();
    reportLocked();
}
int padHeld(){
    const auto t=answered.load();
    return t && GetTickCount64()-t<200?held.load():-1;
}
bool buttonsHeld(){
    const auto t=answered.load();
    return t && GetTickCount64()-t<200 && anyDown;
}
std::optional<PadSides> padSides(bool take){
    if(!take){sidesUntil=0;return {};}
    enableGamePad();
    attachSteam();                      // nobody is told of a controller that is not there
    const auto now=GetTickCount64(),t=answered.load();
    sidesUntil=now+200;
    if(!t || now-t>=200) return {};
    const int s=sideways_.load();
    return PadSides{(s&1)!=0,(s&2)!=0};
}
bool padPlays(){return pilot.plays();}
std::optional<XINPUT_GAMEPAD> padSeen(){
    std::lock_guard lock(guard);
    const auto t=answered.load();
    return t && GetTickCount64()-t<200?std::optional(whole):std::nullopt;
}
std::optional<XINPUT_GAMEPAD> padOwn(){
    std::lock_guard lock(guard);
    const auto* p=pilot.own(GetTickCount64());
    return p?std::optional(*p):std::nullopt;
}
void publishPad(const XINPUT_GAMEPAD* pad){publishPad(pad,{});}
void publishPad(const XINPUT_GAMEPAD* pad,ScanRequest scan,unsigned traceMask){
    publishPadChecked(pad,scan,traceMask);
}
bool tracePadReady(){
    std::lock_guard lock(guard);
    return installed && !menu::trace.manual && !testWindow && gameFocused() && weaponhold::working();
}
static bool deliver(const XINPUT_GAMEPAD* pad,ScanRequest scan,unsigned traceMask,bool asked=false){
    if(menu::trace.manual) return false;
    if(pad && touched(*pad)) haptics::wish.handsUsed(haptics::clock());
    if(pad){
        attachSteam();
        steampad::Route::offer();
    }
    // Optional mixed-controller check on Present. Never call Steam from
    // readPad or while holding the pad lock. No Steam initialization or writes.
    static const bool observeSteam=[](){
        wchar_t value[2]{};
        return GetEnvironmentVariableW(L"AC6VR_STEAM_PRIORITY",value,2)==1 && value[0]==L'1';
    }();
    bool active=false;
    // Not in a background run: the physical devices are isolated there, and the
    // user's own controller, in use elsewhere, must not hold back the game-local pad.
    if(observeSteam && !background::active() && pad && installed && !diagnoseTest && gameFocused()){
        static menu::steam::Api api;
        static SteamPriority priority;
        menu::steam::Sample value{};
        const auto status=api.poll(value);
        active=priority.active(status,value);
    }
    std::lock_guard lock(guard);
    return delivery.publish(overlay,pad,scan,traceMask,GetTickCount64(),gameFocused(),installed && !testWindow,active,weaponhold::working(),asked);
}
// What comes from the cockpit levers. The game gets the value behind its own rest. The normal view has no levers:
// there a stick is the stick of a gamepad, rest and all.
bool publishPadChecked(const XINPUT_GAMEPAD* pad,ScanRequest scan,unsigned traceMask,bool asked){
    static const StickRest rest=[]{
        wchar_t value[2]{};
        const bool off=GetEnvironmentVariableW(L"AC6VR_LEVER_REST",value,2)==1 && value[0]==L'0';
        return off?StickRest{}:gameRest;
    }();
    if(!pad) return deliver(pad,scan,traceMask,asked);
    const auto lifted=pastRest(*pad,viewmode::cockpit()?rest:StickRest{});
    return deliver(&lifted,scan,traceMask,asked);
}
// The pad steps of AC6VR_TEST_PAD_PLAN go the whole way of the VR pad, from the Present on,
// but as written: they say what the game itself gets.
void publishPlanPad(){
    static const bool wanted=[]{
        static wchar_t text[2048]{};
        const auto n=background::active()?GetEnvironmentVariableW(L"AC6VR_TEST_PAD_PLAN",text,2048):0;
        return n && n<2048 && wcsstr(text,L"pad:");
    }();
    if(!wanted || menu::trace.manual) return;
    using Read=bool(*)(XINPUT_GAMEPAD*);
    static const auto read=[]{
        auto boot=GetModuleHandleW(L"AC6VRBoot.dll");
        return boot?reinterpret_cast<Read>(GetProcAddress(boot,"GaragePlanPad")):nullptr;
    }();
    if(!read) return;
    enableGamePad();
    attachSteam();
    steampad::Route::offer(); // the game has found the stand-in before the first step
    static bool playing=false;
    XINPUT_GAMEPAD pad{};
    if(read(&pad)){deliver(&pad,{},0);playing=true;}
    else if(playing){
        playing=false;
        publishPad(nullptr);
        std::lock_guard lock(guard);
        LOGI("AC TEST pad plan through Steam Input: polls=%u adjusted=%u lists=%u",steamPolls,steamMixed,steampad::Route::asked());
    }
}
// The made-up keyboard and mouse of an unattended run, on the monitor and in the headset alike. Nobody who plays has them.
void openTestKeys(){
    static const bool open=[]{
        if(!testdrive::typist()) return false;
        menuinput::state().hands=[](DWORD size,void* data){testdrive::typist()->give(size,data);};
        LOGI("Test keys: made-up keyboard and mouse open");
        return true;
    }();
    (void)open;
}
bool watchGamePad(HWND game,ScanRequest scan,bool keyboard){
    enableGamePad();
    attachSteam();
    openTestKeys();
    static const bool keys=[]{
        menuinput::state().add=[](BYTE* k){desktop::scanTap().keys(k,GetTickCount64());};
        return true;
    }();
    (void)keys;
    const auto test=testdrive::read(game);
    desktop::scanTap().publish(test?ScanRequest{}:scan,keyboard?desktop::scanKey(desktop::keyTable()):0,gameFocused(),GetTickCount64());
    return test && deliver(&*test,scan,0);
}
void tapScan(ScanRequest scan,bool look){
    openTestKeys();
    if(look){
        static bool said;
        if(!std::exchange(said,true)) LOGI("No controller so far: the MOD looks on at the gamepad");
        enableGamePad();attachSteam();
    }
    if(const auto own=testdrive::own()){                    // from the title on, there the game has a real one without any help
        enableGamePad();attachSteam();
        steampad::Route::offer();
        std::lock_guard lock(guard);
        testOwn=own;
    }
    desktop::scanTap().publish(scan,0,gameFocused(),GetTickCount64());
}
void checkSwitchHand(const HandInput (&hands)[2],const Buttons (&buttons)[2],const Levers& levers,
                     const XrPosef& panel,ULONGLONG sampleMs,const AuxSwitches& aux,const Ignition& ignition,
                     const XINPUT_GAMEPAD* menu,unsigned gloves){
    std::lock_guard lock(guard);
    overlay.observe(hands,buttons,levers,panel,sampleMs,aux,ignition,menu,gloves);
}
// Synchronous local simulation entry. GetState alone has neither an actor
// identity nor the post-aim yaw, so no motor commands are issued from readPad.
extern "C" __declspec(dllexport) locomotion::Result AC6VRResolveLocomotionV1(
    const locomotion::Local* local,const locomotion::Movement* move,
    const locomotion::Aim* aim,locomotion::Command* motor) noexcept {
    if(menu::trace.manual) return locomotion::Result::inactive;
    return locomotion::resolve(local,move,aim,motor);
}
static_assert(std::is_same_v<decltype(&AC6VRResolveLocomotionV1),locomotion::ResolveV1>);
}
