#include "garage.hpp"
#include "memory_hold.hpp"
#include "save_guard.hpp"
#include "window_fit.hpp"
#include "midhook.h"
#include "log.h"
#include <windows.h>
#include <intrin.h>
#include <MinHook.h>
#include <algorithm>
#include <string>
#include <atomic>
#include <cwchar>

// This native module loads before the game applies its graphics settings.
// Only the offline profile uses it. Do not change the desktop resolution.
namespace {
bool high,larger,background,hold,fitting;
std::atomic<unsigned> seen{};
void windowResolution(ervr::MidHookRegs* regs,void*){
    auto item=reinterpret_cast<const uint32_t*>(regs->rdi);
    // AC6 exits the entire enumeration at the first oversize mode (e.g.
    // 1920x1200). Extend the bounds before that entry, not at 2560x1440.
    // The list ends with 3840x2160; 3440x1440 comes before 3200x1800.
    auto n=seen.fetch_add(1);
    if(n<20) LOGI("Window list %ux%u bounds %ux%u",item[0],item[1],unsigned(regs->r14),unsigned(regs->r15));
    regs->r14=std::max<uint64_t>(regs->r14,larger?3840:2560);
    regs->r15=std::max<uint64_t>(regs->r15,larger?2160:1440);
}
bool selectWindowSize(){
    constexpr unsigned char expected[]={0x44,0x39,0x37,0x0f,0x8f,0xaf,0,0,0,
        0x44,0x39,0x7f,0x04,0x0f,0x8f,0xa5,0,0,0};
    auto at=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr))+0x177e657;
    return !std::memcmp(at,expected,sizeof(expected)) &&
        ervr::MidHookInstall(at,windowResolution,nullptr)!=nullptr;
}
WNDPROC originalProc;
decltype(&RegisterClassExW) realRegister;

// AC6VR.exe --memory-garage only (AC6VR_MEMORY_HOLD=1 on a silent core
// garage). AC6 ignores the synthetic title confirm while another
// application owns the foreground, so the game is told that its window is
// the active one: activation is presented once when the window is shown and
// later deactivations are reported as activations. Only calls made from the
// game image get the game window back; the add-on, ReShade and me3 still see
// the real desktop. The game window is placed behind the other windows and
// never moves the cursor, clips it, sends input or reads a physical
// keyboard, mouse or controller while it believes it is in front.
HWND gameWindow{},returnTo{};
ULONGLONG holdStart{};
UINT returnMessage{},presentMessage{};
bool presented{},placing{},returning{},behind=true;
uintptr_t imageBegin{},imageEnd{};
std::atomic<unsigned> answered{};
bool fromGame(void* at){
    const auto a=reinterpret_cast<uintptr_t>(at);
    return a>=imageBegin && a<imageEnd;
}
void once(unsigned bit,const char* what){
    if(!(answered.fetch_or(bit)&bit)) LOGI("Memory hold: %s answered locally",what);
}
decltype(&GetForegroundWindow) realForeground;
decltype(&GetActiveWindow) realActive;
decltype(&SetForegroundWindow) realSetForeground;
decltype(&ClipCursor) realClip;
decltype(&SetCursorPos) realSetCursor;
decltype(&GetCursorPos) realGetCursor;
decltype(&GetAsyncKeyState) realAsyncKey;
decltype(&SendInput) realSendInput;
decltype(&ShowWindow) realShow;
decltype(&SetActiveWindow) realSetActive;
decltype(&SetFocus) realSetFocus;
decltype(&BringWindowToTop) realBringToTop;
decltype(&CreateWindowExW) realCreate;
decltype(&SetWindowPos) realPlace;
decltype(&DefWindowProcW) realDefault;
std::atomic<unsigned> traced{};
using PadGet=DWORD(WINAPI*)(DWORD,void*);
using PadSet=DWORD(WINAPI*)(DWORD,void*);
PadGet realPadGet;
PadSet realPadSet;
HWND WINAPI holdForeground(){
    if(gameWindow && fromGame(_ReturnAddress())){once(1,"game GetForegroundWindow");return gameWindow;}
    return realForeground();
}
HWND WINAPI holdActive(){
    if(gameWindow && fromGame(_ReturnAddress())){once(2,"game GetActiveWindow");return gameWindow;}
    return realActive();
}
// Run 3 still saw one real activation about 5 s after launch (about 60 ms),
// right after the game's SetFocus. Name any other module that activates.
void foreign(const char* what,void* at){
    HMODULE module{};
    wchar_t name[MAX_PATH]{};
    if(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          static_cast<LPCWSTR>(at),&module))
        GetModuleFileNameW(module,name,MAX_PATH);
    const wchar_t* base=wcsrchr(name,L'\\');
    if(traced.fetch_add(1)<24) LOGI("Memory hold: %s from %ls t=%llu",what,base?base+1:name,GetTickCount64()-holdStart);
}
// Every caller in this process: the hand-back below uses the trampoline.
BOOL WINAPI holdSetForeground(HWND h){
    if(fromGame(_ReturnAddress())) once(4,"game SetForegroundWindow");
    else foreign("SetForegroundWindow blocked",_ReturnAddress());
    return TRUE;
}
// The first verification run (2026-12-22) saw the game take the real
// foreground for about 250 ms when its window was first shown. Show the
// window without activating it and ignore the game's own activation calls.
int quietShow(int cmd){
    switch(cmd){
    case SW_SHOWNORMAL: case SW_SHOWDEFAULT: case SW_RESTORE: return SW_SHOWNOACTIVATE;
    case SW_SHOW: case SW_SHOWMAXIMIZED: return SW_SHOWNA;
    default: return cmd;
    }
}
// Run 2 still saw two short activations (about 50 ms). Trace the first few
// window calls from the game so a remaining source can be named.
void trace(const char* what,int a,unsigned b){
    if(traced.fetch_add(1)<12) LOGI("Memory hold trace: %s %d 0x%X t=%llu",what,a,b,GetTickCount64()-holdStart);
}
// Calls from this module pass through the hooks unchanged.
void toBottom(HWND h){
    placing=true;
    SetWindowPos(h,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER);
    placing=false;
}
BOOL WINAPI holdShow(HWND h,int cmd){
    const bool game=fromGame(_ReturnAddress());
    if(!game && h && h==gameWindow && quietShow(cmd)!=cmd) foreign("ShowWindow quieted",_ReturnAddress());
    if(game || (h && h==gameWindow)){
        if(game) trace("game ShowWindow",cmd,0);
        // Behind every other window before it is first drawn.
        if(h && h==gameWindow && behind && !IsWindowVisible(h) && cmd!=SW_HIDE) toBottom(h);
        cmd=quietShow(cmd);
    }
    return realShow(h,cmd);
}
BOOL WINAPI holdPlace(HWND h,HWND after,int x,int y,int w,int ht,UINT flags){
    const bool game=fromGame(_ReturnAddress());
    if(!game && h && h==gameWindow && !placing && !(flags&SWP_NOACTIVATE))
        foreign("SetWindowPos without NOACTIVATE",_ReturnAddress());
    if(game || (h && h==gameWindow && !placing)){
        if(game) trace("game SetWindowPos",int(reinterpret_cast<intptr_t>(after)),flags);
        flags|=SWP_NOACTIVATE;
        if(after!=HWND_BOTTOM) flags|=SWP_NOZORDER;
    }
    return realPlace(h,after,x,y,w,ht,flags);
}
// DefWindowProc gives the keyboard focus to a window that receives
// WM_ACTIVATE, which activates it for real when it was not active. Neither the
// presented activation nor a rewritten deactivation may do that.
LRESULT WINAPI holdDefault(HWND h,UINT msg,WPARAM w,LPARAM l){
    if(msg==WM_ACTIVATE && h && h==gameWindow){once(16384,"DefWindowProc WM_ACTIVATE focus");return 0;}
    return realDefault(h,msg,w,l);
}
HWND WINAPI holdSetActive(HWND h){
    if(gameWindow && fromGame(_ReturnAddress())){once(2048,"game SetActiveWindow");return gameWindow;}
    if(gameWindow && h==gameWindow){foreign("SetActiveWindow blocked",_ReturnAddress());return gameWindow;}
    return realSetActive(h);
}
HWND WINAPI holdSetFocus(HWND h){
    if(gameWindow && fromGame(_ReturnAddress())){once(4096,"game SetFocus");return gameWindow;}
    if(gameWindow && h==gameWindow){foreign("SetFocus blocked",_ReturnAddress());return gameWindow;}
    return realSetFocus(h);
}
BOOL WINAPI holdBringToTop(HWND h){
    if(fromGame(_ReturnAddress())){once(8192,"game BringWindowToTop");return TRUE;}
    if(h && h==gameWindow){foreign("BringWindowToTop blocked",_ReturnAddress());return TRUE;}
    return realBringToTop(h);
}
HWND WINAPI holdCreate(DWORD ex,LPCWSTR cls,LPCWSTR name,DWORD style,int x,int y,int w,int h,
                       HWND parent,HMENU menu,HINSTANCE instance,LPVOID param){
    const bool game=fromGame(_ReturnAddress()) && cls && !IS_INTRESOURCE(cls) &&
        !wcscmp(cls,L"ARMORED CORE VI FIRES OF RUBICON") && (style&WS_VISIBLE);
    auto window=realCreate(ex,cls,name,game?style&~WS_VISIBLE:style,x,y,w,h,parent,menu,instance,param);
    if(game && window){
        LOGI("Memory hold: game window created hidden, shown without activation");
        if(behind) toBottom(window);
        ShowWindow(window,SW_SHOWNA);
    }
    return window;
}
// The remaining answers apply to every caller in this process, so that a
// hook chain through ReShade cannot hide the game as the caller.
BOOL WINAPI holdClip(const RECT*){once(8,"ClipCursor");return TRUE;}
BOOL WINAPI holdSetCursor(int,int){once(16,"SetCursorPos");return TRUE;}
BOOL WINAPI holdGetCursor(LPPOINT p){
    once(32,"GetCursorPos");
    if(!p) return FALSE;
    RECT r{};
    if(gameWindow && GetClientRect(gameWindow,&r)){
        POINT c{(r.right-r.left)/2,(r.bottom-r.top)/2};
        if(ClientToScreen(gameWindow,&c)){*p=c;return TRUE;}
    }
    p->x=p->y=0;
    return TRUE;
}
SHORT WINAPI holdAsyncKey(int){once(64,"GetAsyncKeyState");return 0;}
UINT WINAPI holdSendInput(UINT count,LPINPUT,int){once(128,"SendInput");return count;}
DWORD WINAPI holdPadGet(DWORD user,void* state){
    // The AC TEST pad plan's scripted state for the game (garage.cpp), else isolated.
    if(ac6::planPadState(user,state,reinterpret_cast<uintptr_t>(_ReturnAddress()))) return ERROR_SUCCESS;
    once(256,"XInputGetState");return ERROR_DEVICE_NOT_CONNECTED;
}
DWORD WINAPI holdPadSet(DWORD,void*){once(512,"XInputSetState");return ERROR_DEVICE_NOT_CONNECTED;}
template<class T> bool hook(void* target,T detour,T* original){
    return target && MH_CreateHook(target,reinterpret_cast<void*>(detour),reinterpret_cast<void**>(original))==MH_OK &&
           MH_EnableHook(target)==MH_OK;
}
void findGame(){
    const auto image=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
    const auto nt=reinterpret_cast<const IMAGE_NT_HEADERS*>(image+dos->e_lfanew);
    imageBegin=image;
    imageEnd=image+nt->OptionalHeader.SizeOfImage;
}
// The window of the headset's picture on a smaller monitor (window_fit.hpp). AC6VR_WINDOW_FIT=0: as large as the picture, as until 42t.
// Before installHold(), which has its own answer for ClipCursor.
void installFit(){
    wchar_t off[4]{};
    if(GetEnvironmentVariableW(L"AC6VR_WINDOW_FIT",off,4)!=1 || off[0]!=L'0'){
        const auto user=GetModuleHandleW(L"user32.dll");
        fitting=ac6::windowfit::install([&](const char* name,auto detour,auto original){
            return hook(reinterpret_cast<void*>(GetProcAddress(user,name)),detour,original);
        },!hold,&fromGame,[](const char* line){LOGI("%s",line);});
    }
    LOGI("Game window: fits the monitor=%d",fitting);
}
void installHold(){
    holdStart=GetTickCount64();
    returnMessage=RegisterWindowMessageW(L"AC6VR.MemoryHold.Return");
    presentMessage=RegisterWindowMessageW(L"AC6VR.MemoryHold.Present");
    wchar_t value[24]{};
    auto n=GetEnvironmentVariableW(L"AC6VR_RETURN_FOCUS",value,24);
    if(n && n<24) returnTo=reinterpret_cast<HWND>(static_cast<uintptr_t>(wcstoull(value,nullptr,16)));
    n=GetEnvironmentVariableW(L"AC6VR_HOLD_BEHIND",value,24);
    behind=!(n==1 && value[0]==L'0');
    auto user=GetModuleHandleW(L"user32.dll");
    auto at=[&](const char* name){return reinterpret_cast<void*>(GetProcAddress(user,name));};
    const bool focus=hook(at("GetForegroundWindow"),&holdForeground,&realForeground) &&
        hook(at("GetActiveWindow"),&holdActive,&realActive) &&
        hook(at("SetForegroundWindow"),&holdSetForeground,&realSetForeground) &&
        hook(at("ShowWindow"),&holdShow,&realShow) &&
        hook(at("SetActiveWindow"),&holdSetActive,&realSetActive) &&
        hook(at("SetFocus"),&holdSetFocus,&realSetFocus) &&
        hook(at("BringWindowToTop"),&holdBringToTop,&realBringToTop) &&
        hook(at("CreateWindowExW"),&holdCreate,&realCreate) &&
        hook(at("SetWindowPos"),&holdPlace,&realPlace) &&
        hook(at("DefWindowProcW"),&holdDefault,&realDefault);
    const bool desk=hook(at("ClipCursor"),&holdClip,&realClip) &&
        hook(at("SetCursorPos"),&holdSetCursor,&realSetCursor) &&
        hook(at("GetCursorPos"),&holdGetCursor,&realGetCursor) &&
        hook(at("GetAsyncKeyState"),&holdAsyncKey,&realAsyncKey) &&
        hook(at("SendInput"),&holdSendInput,&realSendInput);
    LOGI("Memory hold installed focus=%d desktop=%d returnFocus=%d behind=%d",focus,desk,returnTo!=nullptr,behind);
}
void hookPad(){
    auto pad=GetModuleHandleW(L"XINPUT9_1_0.dll");
    const bool ok=pad && hook(reinterpret_cast<void*>(GetProcAddress(pad,"XInputGetState")),&holdPadGet,&realPadGet) &&
        hook(reinterpret_cast<void*>(GetProcAddress(pad,"XInputSetState")),&holdPadSet,&realPadSet);
    LOGI("Memory hold controllers isolated=%d",ok);
}
void presentHold(HWND h){
    hookPad();
    ac6::isolateInput();
    bool placed=false;
    if(behind){
        placing=true;
        placed=SetWindowPos(h,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER)!=FALSE;
        placing=false;
    }
    CallWindowProcW(originalProc,h,WM_ACTIVATEAPP,TRUE,0);
    CallWindowProcW(originalProc,h,WM_ACTIVATE,MAKEWPARAM(WA_ACTIVE,0),0);
    LOGI("Memory hold: window behind=%d, activation presented to the game",placed);
}
// True when the message is consumed here.
bool holdMessage(HWND h,UINT msg,WPARAM& w,LPARAM l){
    if(msg==WM_NCDESTROY){if(h==gameWindow) gameWindow=nullptr;return false;}
    if(!gameWindow) gameWindow=h;
    if(h!=gameWindow) return false;
    if(msg && msg==presentMessage){presentHold(h);return true;}
    if(msg && msg==returnMessage){
        returning=false;
        const bool ok=returnTo && IsWindow(returnTo) &&
            (realSetForeground?realSetForeground(returnTo):SetForegroundWindow(returnTo));
        LOGI("Memory hold: real activation, foreground handed back=%d",ok);
        return true;
    }
    switch(msg){
    case WM_ACTIVATEAPP:
        if(!w){w=TRUE;return false;}
        trace("real WM_ACTIVATEAPP",1,0);
        if(returnTo && !returning && ac6::hold::returnFocus(GetTickCount64()-holdStart))
            returning=PostMessageW(h,returnMessage,0,0)!=FALSE;
        return false;
    case WM_ACTIVATE:
        if(LOWORD(w)==WA_INACTIVE) w=MAKEWPARAM(WA_ACTIVE,HIWORD(w));
        return false;
    case WM_KILLFOCUS:
        return true;
    case WM_SHOWWINDOW:
        if(w && !presented) presented=PostMessageW(h,presentMessage,0,0)!=FALSE;
        return false;
    case WM_WINDOWPOSCHANGED:
        if(l && (reinterpret_cast<const WINDOWPOS*>(l)->flags&SWP_SHOWWINDOW) && !presented)
            presented=PostMessageW(h,presentMessage,0,0)!=FALSE;
        return false;
    }
    return false;
}
LRESULT CALLBACK gameProc(HWND h,UINT msg,WPARAM w,LPARAM l){
    if(hold && holdMessage(h,msg,w,l)) return 0;
    if(background && !placing && msg==WM_WINDOWPOSCHANGING && l){
        auto pos=reinterpret_cast<WINDOWPOS*>(l);
        pos->flags|=SWP_NOACTIVATE|SWP_NOZORDER;
    }
    if(fitting) ac6::windowfit::before(h,msg,l);
    auto result=CallWindowProcW(originalProc,h,msg,w,l);
    if(fitting) ac6::windowfit::after(h,msg,l,result);
    else if(msg==WM_GETMINMAXINFO && high && l){
        auto limits=reinterpret_cast<MINMAXINFO*>(l);
        limits->ptMaxTrackSize.x=std::max(2624L,limits->ptMaxTrackSize.x);
        limits->ptMaxTrackSize.y=std::max(1568L,limits->ptMaxTrackSize.y);
    }
    return result;
}
ATOM WINAPI registerClass(const WNDCLASSEXW* c){
    if(!c || !c->lpszClassName || IS_INTRESOURCE(c->lpszClassName) ||
       wcscmp(c->lpszClassName,L"ARMORED CORE VI FIRES OF RUBICON") || originalProc)
        return realRegister(c);
    auto local=*c;
    originalProc=c->lpfnWndProc;
    local.lpfnWndProc=gameProc;
    auto result=realRegister(&local);
    if(!result) originalProc=nullptr;
    LOGI("Game class registered=%d, noactivate=%d",result!=0,background);
    return result;
}
bool enabled(const wchar_t* name){
    wchar_t opt[8]{};
    return GetEnvironmentVariableW(name,opt,8)==1 && opt[0]==L'1';
}
}
// Also when me3's own change of the save's name is gone (save_guard.hpp). AC6VR_SAVE_GUARD=0: without it. AC6VR_SAVE_GUARD_TRIAL, in a test on
// its own copy of the save: that copy is refused, to see what the game does.
void guardSave(){
    wchar_t off[4]{},name[80]{},trial[80]{};
    if(GetEnvironmentVariableW(L"AC6VR_SAVE_GUARD",off,4)==1 && off[0]==L'0') return;
    if(GetEnvironmentVariableW(L"AC6VR_SAVEFILE",name,80)>=80) name[0]=0;
    if(!enabled(L"AC6VR_TEST_SAVE") || GetEnvironmentVariableW(L"AC6VR_SAVE_GUARD_TRIAL",trial,80)>=80) trial[0]=0;
    ac6::saveguard::install(GetModuleHandleW(nullptr),ac6::saveguard::choose(name,trial),[](const char* line){LOGI("%s",line);});
}
extern "C" __declspec(dllexport) void GarageReady(BOOL allow){ac6::garageReady(allow!=0);}
BOOL WINAPI DllMain(HINSTANCE self,DWORD why,LPVOID){
    if(why!=DLL_PROCESS_ATTACH) return TRUE;
    wchar_t path[1024]{},mode[32]{};
    if(!GetModuleFileNameW(nullptr,path,1023) || !wcsrchr(path,L'\\') ||
       _wcsicmp(wcsrchr(path,L'\\')+1,L"armoredcore6.exe") ||
       GetModuleHandleW(L"EasyAntiCheat_EOS.dll") || GetModuleHandleW(L"EasyAntiCheat_x64.dll") ||
       !GetEnvironmentVariableW(L"AC6VR_OFFLINE_PROFILE",mode,31) ||
       (wcscmp(mode,L"mock") && wcscmp(mode,L"motion") && wcscmp(mode,L"replay"))) return TRUE;
    high=enabled(L"AC6VR_HD");
    // The launcher only passes on sizes of the game's own list.
    wchar_t size[16]{};
    larger=GetEnvironmentVariableW(L"AC6VR_GAME_SIZE",size,16)>0 && wcscmp(size,L"2560x1440");
    bool garage=enabled(L"AC6VR_GARAGE_TEST");
    // AC6VR_BACKGROUND=1: any offline mock run (AC TEST included) behind
    // other windows, with the same focus answers and input isolation as the
    // memory hold. The add-on then drives it with its own synthetic input.
    // The headset path (replay) stays in front, except against the test
    // runtime of tests/paced_runtime.cpp: the launcher sets this name only
    // for --test-headset and removes it everywhere else.
    const bool flat=wcscmp(mode,L"replay") || GetEnvironmentVariableW(L"AC6VR_TEST_HEADSET",nullptr,0)>1;
    const bool behindAll=enabled(L"AC6VR_BACKGROUND") && flat;
    background=garage && (wcscmp(mode,L"replay") || behindAll) && (!enabled(L"AC6VR_CORE_INSPECT") || behindAll);
    hold=background && ((!wcscmp(mode,L"mock") && enabled(L"AC6VR_CORE_GARAGE") && enabled(L"AC6VR_MEMORY_HOLD")) ||
                        behindAll);
    if(!GetModuleFileNameW(self,path,1023) || !wcsrchr(path,L'\\')) return TRUE;
    ervr::LogInit(std::wstring(path,wcsrchr(path,L'\\')+1)+L"boot.log",ervr::LogLevel::Info);
    guardSave();
    if(!high && !garage) return TRUE;
    if(high) LOGI("Early HD request installed=%d larger=%d",selectWindowSize(),larger);
    if(MH_Initialize()!=MH_OK) return TRUE;
    findGame();
    if(high) installFit();
    auto target=reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"RegisterClassExW"));
    if(target && MH_CreateHook(target,reinterpret_cast<void*>(registerClass),reinterpret_cast<void**>(&realRegister))==MH_OK)
        MH_EnableHook(target);
    if(hold) installHold();

    return TRUE;
}
