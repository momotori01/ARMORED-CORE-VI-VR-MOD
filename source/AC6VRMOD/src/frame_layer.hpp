#pragma once
// OFXR Bridge (0.5.1, GPL-3.0, github.com/tig3rmast3r/OFXR-Bridge) in this game alone: it makes a picture between two of the
// game's, so 45 drawn ones are seen as 90. It is an OpenXR layer: our loader takes it in between us and the headset's runtime
// when three variables of this process say so. Nothing is registered on the PC and its tray program is not used.
//
//   AC6VR_OFXR=1        the copy in the folder "ofxr" beside the add-on
//   AC6VR_OFXR=<path>   the copy in that folder (measuring)
//   AC6VR_OFXR_CONNECTIONS=1   measuring: only the first connection of the run has it, so that one run shows the game
//                       with it and, after the headset was away once, without it again
//
// The folder must be one that can be written to: OFXR notes there whether it is on. A copy the player's own tray has armed
// is used instead of ours. Without all its files, or when no connection comes about with it, the game goes on without it.
// Not together with AC6VR_PACED: that loop gives the headset a picture at every refresh, and the layer would see no half rate.
// So where the layer is asked for and all its files are there, the direct loop runs, unless AC6VR_PACED=1 was written by hand.
//
// The second eye is made by running the game's own command lists again (ReplayStereo), and a call to the graphics card
// counts as the game's there unless it is known not to be: foreign_calls.hpp tells OFXR's by the code they come from.
#include <windows.h>
#include <unknwn.h>
#include "foreign_calls.hpp"
#include <array>
#include <atomic>
#include <cwctype>
#include <cstdint>
#include <iterator>
#include <string>

namespace ac6::framelayer {

inline constexpr const wchar_t* kDll=L"XR_APILAYER_XRFrameBridge_diagnostic.dll";
inline constexpr std::array kFiles{kDll,L"ofxr_openxr_layer.json",L"ofxr_bridge.ini",L"Profiles\\armoredcore6.exe.ini"};
inline constexpr const wchar_t* kLayer=L"XR_APILAYER_OFXRBridge";
inline constexpr std::array kVariables{L"XR_API_LAYER_PATH",L"XR_ENABLE_API_LAYERS",L"OFXR_BRIDGE_PROFILE_DIR"};

enum class State : uint8_t { off, missing, theirs, on, refused, paced, byHand, spent };
[[nodiscard]] constexpr const char* name(State s) noexcept {
    switch(s){
    case State::off: return "off";
    case State::missing: return "on, but a file is missing: without it";
    case State::theirs: return "on: the player's own copy, armed by its tray";
    case State::on: return "on";
    case State::refused: return "on, but no connection came about with it: without it";
    case State::paced: return "on, but not together with AC6VR_PACED: without it";
    case State::byHand: return "layers were asked for by hand (XR_ENABLE_API_LAYERS): left as they are";
    case State::spent: return "off again: it was asked for the first connections only (AC6VR_OFXR_CONNECTIONS)";
    }
    return "?";
}
inline std::atomic<State> state{State::off};
inline std::atomic<unsigned> sessions{};    // made with our copy in between

// The folder the setting names; empty: off.
[[nodiscard]] inline std::wstring folder(const std::wstring& setting,const std::wstring& addon) {
    if(setting.empty() || setting==L"0") return {};
    if(setting==L"1") return addon+L"\\ofxr";
    return setting.size()>2 && setting[1]==L':'?setting:std::wstring{};
}
[[nodiscard]] inline const wchar_t* missing(const std::wstring& dir) {
    for(const auto* file:kFiles) if(GetFileAttributesW((dir+L"\\"+file).c_str())==INVALID_FILE_ATTRIBUTES) return file;
    return nullptr;
}
// Does the setting of the layer take the place of the loop at every refresh? `paced`: AC6VR_PACED as it was written.
[[nodiscard]] inline bool direct(const std::wstring& setting,const std::wstring& paced,const std::wstring& addon) {
    const auto dir=folder(setting,addon);
    return !dir.empty() && paced!=L"1" && !missing(dir);
}
[[nodiscard]] inline std::wstring setting(const wchar_t* key) {
    wchar_t text[1024]{};
    const auto n=GetEnvironmentVariableW(key,text,DWORD(std::size(text)));
    return n<std::size(text)?std::wstring(text,n):std::wstring{};
}
// Asked in every frame: the files are looked for once. Without the layer again (it brought no connection) the usual loop may run.
[[nodiscard]] inline bool direct() {
    static const bool wanted=[]{
        HMODULE self{};
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&missing),&self);
        wchar_t own[1024]{};
        GetModuleFileNameW(self,own,DWORD(std::size(own)));
        const std::wstring path=own;
        return direct(setting(L"AC6VR_OFXR"),setting(L"AC6VR_PACED"),path.substr(0,path.find_last_of(L"\\/")));
    }();
    const auto now=state.load();
    return wanted && now!=State::refused && now!=State::spent;
}
// The value of the registry's list of layers that are always loaded: 0 = armed. By the file's name, not its folder's.
[[nodiscard]] inline bool armed(std::wstring manifest,DWORD type,DWORD value) {
    if(const auto at=manifest.find_last_of(L"\\/");at!=manifest.npos) manifest.erase(0,at+1);
    for(auto& c:manifest) c=wchar_t(towlower(c));
    return type==REG_DWORD && !value && (manifest.find(L"xrframebridge")!=manifest.npos || manifest.find(L"ofxr")!=manifest.npos);
}
[[nodiscard]] inline bool armedByTray(HKEY root) {      // read only: nothing is ever written there
    HKEY key{};
    if(RegOpenKeyExW(root,L"Software\\Khronos\\OpenXR\\1\\ApiLayers\\Implicit",0,KEY_QUERY_VALUE,&key)) return false;
    bool found=false;
    for(DWORD i=0;i<256 && !found;++i){
        wchar_t manifest[1024]{};
        DWORD length=DWORD(std::size(manifest)),type=0,value=1,bytes=sizeof(value);
        const auto r=RegEnumValueW(key,i,manifest,&length,nullptr,&type,reinterpret_cast<BYTE*>(&value),&bytes);
        if(r==ERROR_NO_MORE_ITEMS) break;
        found=r==ERROR_SUCCESS && armed(manifest,type,value) && GetFileAttributesW(manifest)!=INVALID_FILE_ATTRIBUTES;
    }
    RegCloseKey(key);
    return found;
}
[[nodiscard]] inline bool armedByTray() { return armedByTray(HKEY_CURRENT_USER) || armedByTray(HKEY_LOCAL_MACHINE); }
// Both the process's variables (the loader reads those) and the C runtime's own copy of them, which OFXR may read.
inline void variable(const wchar_t* key,const wchar_t* value) {
    SetEnvironmentVariableW(key,value);
    if(const auto crt=GetModuleHandleW(L"ucrtbase.dll"))
        if(const auto put=reinterpret_cast<int(__cdecl*)(const wchar_t*,const wchar_t*)>(reinterpret_cast<void*>(GetProcAddress(crt,"_wputenv_s")))) put(key,value?value:L"");
    if(!value) SetEnvironmentVariableW(key,nullptr);
}
// The loader's two go right after the call: programs the game starts do not get the layer. The third stays while the layer
// is in use: OFXR may look for its settings again later, and without it would make a folder of its own on the player's PC.
inline void leave(bool all) {
    SetEnvironmentVariableW(kVariables[0],nullptr);SetEnvironmentVariableW(kVariables[1],nullptr);
    if(all) variable(kVariables[2],nullptr);
}
inline void enter(const std::wstring& dir) {
    SetEnvironmentVariableW(kVariables[0],dir.c_str());SetEnvironmentVariableW(kVariables[1],kLayer);variable(kVariables[2],dir.c_str());
}
// While a headset is looked for an instance is made and dropped every few seconds: the DLL stays loaded after the first.
inline void keep() { HMODULE module{};GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN,kDll,&module); }

// AC6VR_OFXR_CONNECTIONS: so many sessions with it, then without. 0: no such limit.
[[nodiscard]] inline unsigned limit() {
    wchar_t text[8]{};
    const auto n=GetEnvironmentVariableW(L"AC6VR_OFXR_CONNECTIONS",text,DWORD(std::size(text)));
    if(!n || n>2) return 0;
    unsigned value=0;
    for(DWORD i=0;i<n;++i){
        if(text[i]<L'0' || text[i]>L'9') return 0;
        value=value*10+unsigned(text[i]-L'0');
    }
    return value;
}
// Around the one call that makes the instance. `make` returns a negative number when it failed.
// Variables the player or a test has set by hand are left as they are. `paced`: the frame loop of AC6VR_PACED is asked for.
// Whatever came in with the instance is known to the replay before the first call through it (foreign_calls.hpp):
// the session is made right after this, and a layer draws while it is made.
template<class Make> auto with(HMODULE addon,Make&& make,bool paced=false) {
    const auto plainly=[&]{auto r=make();if(r>=0) foreign::sweep();return r;};
    if(GetEnvironmentVariableW(kVariables[1],nullptr,0)){state=State::byHand;return plainly();}
    wchar_t text[1024]{},own[1024]{};
    const auto n=GetEnvironmentVariableW(L"AC6VR_OFXR",text,DWORD(std::size(text)));
    if(!n || n>=std::size(text) || state==State::refused || state==State::spent) return plainly();
    GetModuleFileNameW(addon,own,DWORD(std::size(own)));
    const std::wstring path=own,dir=folder(text,path.substr(0,path.find_last_of(L"\\/")));
    if(dir.empty()) return plainly();
    if(paced){state=State::paced;return plainly();}
    if(const auto most=limit();most && sessions>=most){state=State::spent;leave(true);return plainly();}
    if(armedByTray()){state=State::theirs;return plainly();}
    if(missing(dir)){state=State::missing;return plainly();}
    enter(dir);
    auto r=make();
    leave(false);
    if(r>=0){keep();foreign::sweep();state=State::on;return r;}
    leave(true);
    const auto plain=plainly();    // is it the headset that is not there, or is it the layer?
    if(plain>=0) state=State::refused;
    return plain;
}

// What the log should say, once for each change; null: nothing new. Any thread.
[[nodiscard]] inline const char* news() {
    static std::atomic<State> told{State::off};
    const auto now=state.load();
    return told.exchange(now)==now?nullptr:name(now);
}
// How xrCreateSession went. Twice in a row in vain with the layer: from then on without it.
inline void session(bool made) {
    static std::atomic<int> vain{};
    if(made && state==State::on) ++sessions;
    if(made || state!=State::on) vain=0;
    else if(++vain>=2){state=State::refused;leave(true);vain=0;}
}

// Is such a layer in this program at all: ours, the player's own, or one asked for by hand?
[[nodiscard]] inline bool present() noexcept {
    for(const auto* module:foreign::kModules) if(GetModuleHandleW(module)) return true;
    return false;
}
// The graphics device and the queue a session was made with. A layer in between keeps using both until the instance is
// destroyed: its own threads, and what it puts away when the session goes. At the end of the game that is after the game
// let go of them, so one reference each is held from the session's making until the instance is gone. The thread that draws.
struct Held { IUnknown* device{}; IUnknown* queue{}; };
inline Held held;
inline void letGo() noexcept {
    if(held.queue) held.queue->Release();
    if(held.device) held.device->Release();
    held={};
}
// A connection that could not be closed stays open to the end of the program, and so does what it uses.
inline void abandon() noexcept { held={}; }
inline void hold(IUnknown* device,IUnknown* queue,bool layer=present()) noexcept {
    letGo();
    if(!layer || !device || !queue) return;
    device->AddRef();
    queue->AddRef();
    held={device,queue};
}
[[nodiscard]] inline bool holds(const void* queue) noexcept { return queue && static_cast<const void*>(held.queue)==queue; }

// Is the layer's code among the callers? For the small program that looks at OFXR alone (ofxr_probe.cpp).
[[nodiscard]] inline bool here() noexcept {
    const auto module=reinterpret_cast<const unsigned char*>(GetModuleHandleW(kDll));
    if(!module) return false;
    const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS*>(module+reinterpret_cast<const IMAGE_DOS_HEADER*>(module)->e_lfanew);
    const auto* end=module+nt->OptionalHeader.SizeOfImage;
    void* calls[62]{};
    const auto n=RtlCaptureStackBackTrace(0,DWORD(std::size(calls)),calls,nullptr);
    for(int i=0;i<n;++i) if(calls[i]>=module && calls[i]<end) return true;
    return false;
}

}  // namespace ac6::framelayer
