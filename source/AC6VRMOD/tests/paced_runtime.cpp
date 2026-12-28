// A small OpenXR runtime that behaves like a headset's clock and nothing else.
//
// Built as ac6vr_paced_runtime.dll and named by a manifest through
// XR_RUNTIME_JSON, for one process only: the registered runtime, SteamVR and
// the headset are never touched. The add-on then runs its real path (Display
// in xr.cpp, the static OpenXR loader) inside the real game, and this file
// writes down when each pair was asked for, submitted and finished on the GPU.
// The program may run its frame loop on the thread that draws, or on another one
// (src/xr_pace.hpp): "serial" counts the pictures given back, so a frame that
// submits the previous picture again is told apart; "meant" is the refresh its
// pose was asked for and "asked" when.
// tools: build/tmp/ws-bodycam/tools/pace_report.py turns that into "how often
// would the headset have shown the same picture again".
//
// Settings, all from the environment:
//   AC6VR_HEADSET_PLAN   "75m:20,75s:10,0m:10" - refresh rate, m = the head
//                        moves, s = it is still, seconds. 0 = no pacing at all.
//                        The process is asked to close after the last phase.
//   AC6VR_HEADSET_SIZE   pixels per eye, 2804 (Valve Index at the user's setting)
//   AC6VR_HEADSET_TILES  1 = also read 8x8 small tiles of every eye image back
//   AC6VR_HEADSET_LOAD   "11:1.2" - a stand-in for the game's CPU frame, for programs
//                        that have none: the first xrLocateViews of a frame returns
//                        that many ms later, plus the size of a normal variate times
//                        the second number
//   AC6VR_HEADSET_LOG    folder of the records, default: next to this DLL
//   AC6VR_HEADSET_SHOTS  seconds between small pictures (every fourth pixel) of
//                        the left eye and the flat panel, 0 = none. The pair
//                        they are taken from is marked in the table.
//   AC6VR_HEADSET_PAD    "10>pad:btn=A:100;wait:2000/60>pad:lx=9000:3000": at
//                        10 s and 60 s after the first pair the game reads
//                        these steps (src/pad_plan.hpp) as its controller 0.
//                        This process only; no real device is involved.
//   AC6VR_HEADSET_DRIVE  1 = a program outside moves the head and both hands of a
//                        Valve Index and asks for pictures, through the mapping
//                        Local\\AC6VR.TestHeadset.<pid> (struct Drive;
//                        build/tmp/ws-bodycam/tools/drive.py). The add-on and its
//                        boot module are then told that the game is in front, as
//                        the game itself is in a background run.
//   AC6VR_HEADSET_SHOT_STEP  every n-th pixel of a picture, 4
//   AC6VR_HEADSET_BURST  "240:8" = while the program outside says so (Drive::flags 4), every picture of both eyes is kept,
//                        240 at most, each 8x8 pixels as one: for faults that last a single frame (headset_burst.hpp).
//                        It takes 1 MB of memory for each and next to nothing of the GPU. 0 = off
//   AC6VR_HEADSET_STALL  "5:3.3" = 5 s after the first pair the queue of the
//                        session stands still for 3.3 s, as on a PC that is
//                        short of memory. The add-on has to go on afterwards.
//   AC6VR_HEADSET_SHORT  the head's orientation as a real runtime may give it. "0.0001" = always this much shorter
//                        than 1. "0.0001~0.02" = anew for every display time: up to 0.0001 too short or too long,
//                        and trembling by up to 0.02 degrees.
//   AC6VR_HEADSET_BREAK  "8:4,6:9q,8:5h" = the first connection breaks 8 s after its first pair of eyes and no
//                        runtime answers for 4 s; the second ends 6 s after its first pair by asking the program to
//                        leave (q), away for 9 s; the third breaks after 8 s, and for 5 s the runtime answers
//                        without a headset (h). Every connection writes a file of its own and starts the plan anew.
//   AC6VR_HEADSET_HIDDEN "20:3" = 20 s after the first pair of eyes the headset shows nothing for 3 s: xrWaitFrame says
//                        shouldRender = false, as SteamVR does behind its dashboard. "2/20:3" = in the second connection only.
//   AC6VR_HEADSET_REPEAT "30:2,40:5" = 30 s after the first pair two frames in a row get the display time of the frame
//                        before them, at 40 s five do: what a layer in between, or a runtime whose clock is set, may
//                        hand out (src/frame_clock.hpp). "2/30:2" = in the second connection only.
//   AC6VR_HEADSET_STEAM  "1:8" = a late program waits as SteamVR lets it (steam_wait.hpp): for the next slot that is still to open, and
//                        at half rate after 1 late frame until 8 in a row were in time; xrWaitFrame tells twice the period then.
//                        "half" = always at half rate, as with motion smoothing. Not set: a late frame starts at once.
//                        Late is the call of xrWaitFrame or the GPU with the frame before it, whichever comes last. A frame loop on
//                        a thread of its own (AC6VR_PACED) asks in time by its making, so here it never goes to half rate: that is
//                        this rule, and no proof of what SteamVR does with it.
//   AC6VR_HEADSET_HANG   "8:12w,30:3s" = 8 s after the first pair xrWaitFrame does not come back for 12 s, at 30 s xrEndFrame (s) for
//                        3 s: a compositor that stands still. In every connection.
#include "../src/pad_plan.hpp"
#include "headset_burst.hpp"
#include "steam_wait.hpp"
#include "MinHook.h"
#include <windows.h>
#include <xinput.h>
#include <intrin.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#define XR_USE_GRAPHICS_API_D3D12
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <openxr/openxr_loader_negotiation.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {
using Microsoft::WRL::ComPtr;

int64_t now(){
    static const int64_t rate=[]{LARGE_INTEGER f;QueryPerformanceFrequency(&f);return f.QuadPart;}();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart/rate*1'000'000'000+t.QuadPart%rate*1'000'000'000/rate;
}
void sleepUntil(int64_t t){
    thread_local const HANDLE timer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
    const int64_t left=t-now()-300'000;
    if(left>0 && timer){
        LARGE_INTEGER due;
        due.QuadPart=-left/100;
        if(SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE)) WaitForSingleObject(timer,1000);
    }
    while(now()<t) YieldProcessor();
}
std::string setting(const char* name,const char* fallback){
    std::string value(GetEnvironmentVariableA(name,nullptr,0),'\0');   // any length: a script or a path may be long
    if(!value.empty()) value.resize(GetEnvironmentVariableA(name,value.data(),DWORD(value.size())));
    return value.empty()?fallback:value;
}

struct Phase { double hz; bool moving; double seconds; };
std::vector<Phase> parsePlan(const std::string& text){
    std::vector<Phase> plan;
    for(size_t at=0;at<text.size();){
        const auto end=std::min(text.find(',',at),text.size());
        double hz=0,seconds=0;
        char kind='m';
        if(sscanf_s(text.substr(at,end-at).c_str(),"%lf%c:%lf",&hz,&kind,1u,&seconds)==3 && hz>=0 && hz<=240 &&
           seconds>0 && seconds<=300 && (kind=='m' || kind=='s')) plan.push_back({hz,kind=='m',seconds});
        at=end+1;
    }
    if(plan.empty()) plan.push_back({75,true,30});
    return plan;
}

struct Break { double at{},away{}; char kind='l'; };
std::vector<Break> breaks(){
    std::vector<Break> list;
    const auto text=setting("AC6VR_HEADSET_BREAK","");
    for(size_t at=0;at<text.size();){
        const auto end=std::min(text.find(',',at),text.size());
        Break b;
        const int n=sscanf_s(text.substr(at,end-at).c_str(),"%lf:%lf%c",&b.at,&b.away,&b.kind,1u);
        if(n>=2 && b.at>0 && b.away>=0) list.push_back(b);
        at=end+1;
    }
    return list;
}
// How many connections ended and until when nobody answers. The loader unloads this file with every instance, so the
// process's environment keeps it.
struct Broken { unsigned count{}; long long until{}; };
Broken broken(){
    Broken b;
    if(sscanf_s(setting("AC6VR_HEADSET_BROKEN","").c_str(),"%u:%lld",&b.count,&b.until)!=2) b={};
    return b;
}
// "20:3,2/40:5": seconds after the first pair of eyes, how much, and before a slash the one connection it is for.
struct Spell { unsigned connection{}; double at{},amount{}; bool done{}; };
std::vector<Spell> spells(const char* name){
    std::vector<Spell> list;
    const auto text=setting(name,"");
    for(size_t at=0;at<text.size();){
        const auto end=std::min(text.find(',',at),text.size());
        const auto part=text.substr(at,end-at);
        const auto slash=part.find('/');
        Spell s;
        if(slash!=part.npos) s.connection=unsigned(atoi(part.c_str()));
        if(sscanf_s(part.c_str()+(slash==part.npos?0:slash+1),"%lf:%lf",&s.at,&s.amount)==2 && s.at>0 && s.amount>0) list.push_back(s);
        at=end+1;
    }
    return list;
}
// Is this instance made with the layer that makes pictures of its own between the program's (src/frame_layer.hpp)? Its
// DLL stays in the process once it was there, so the DLL does not tell: what the loader is told while the instance is made
// does. A copy the player's own tray has armed comes without that, and is told by the DLL.
bool askedLayer(){
    if(setting("XR_ENABLE_API_LAYERS","").find("OFXRBridge")!=std::string::npos) return true;
    return setting("AC6VR_OFXR","").empty() && GetModuleHandleW(L"XR_APILAYER_XRFrameBridge_diagnostic.dll")!=nullptr;
}
// 0: a headset answers. Otherwise the kind of the break that is still going on.
char away(){
    const auto b=broken();
    const auto list=breaks();
    return b.count && b.count<=list.size() && now()<b.until?list[b.count-1].kind:char{};
}

constexpr int tilesAcross=8,tilePixels=32,tileCount=tilesAcross*tilesAcross;
constexpr UINT tileRow=256; // 32 pixels of 4 bytes, on the copy alignment

struct Row {
    unsigned index{},phase{};
    int64_t slot{},waitIn{},waitOut{},acquired{},end{},leftDone{},rightDone{},done{},display{},period{};
    int kind{};            // 0 nothing, 1 flat panel, 2 eyes, 3 eyes and panel
    uint64_t leftValue{},rightValue{},value{};
    unsigned acquires{};
    int reader=-1;
    bool shot{};
    unsigned serial{};     // of the left eye's image
    int64_t meant{},asked{};
    bool hidden{};         // the headset showed nothing (AC6VR_HEADSET_HIDDEN)
};
struct Asked { int64_t display{},at{}; XrQuaternionf turn{}; };
struct Chain {
    std::vector<ComPtr<ID3D12Resource>> images;
    UINT width{},height{};
    DXGI_FORMAT format{};
    uint32_t next{},held=UINT32_MAX,last{};
    unsigned serial{};
    bool waited{};
};
// A player with a gamepad who never switches a controller on (AC6VR_TEST_OWN_PAD, src/test_drive.hpp).
bool noControllers(){
    static const bool none=GetEnvironmentVariableW(L"AC6VR_TEST_OWN_PAD",nullptr,0)!=0;
    return none;
}
struct Reader {
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Resource> buffer;
    const uint8_t* bytes{};
    std::atomic<bool> busy{};
};

// What the tool outside writes. Plain 32-bit fields; drive.py knows the same order.
struct DriveHand {
    uint32_t tracked{};
    float at[3]{},turn[4]{},stick[2]{},trigger{},force{};
    uint32_t buttons{};    // 1 A, 2 B, 4 stick, 8 trackpad pressed hard
};
struct Drive {
    uint32_t magic{},size{};    // this DLL
    uint32_t serial{};          // the tool: odd while it writes
    uint32_t flags{};           // 1 = the head below counts, 2 = close the game, 4 = every picture is kept, 8 = the dashboard is over the game
    float head[7]{};            // metres, quaternion x y z w
    DriveHand hand[2]{};
    uint32_t shot{};            // another number = one picture of both eyes and the panel
    uint32_t frames{},kind{},shots{};   // this DLL: frames, layers of the last one, pictures written
};
constexpr uint32_t driveMagic=0x36434144; // "DAC6"

// One picture on its way to a file: both eyes and flat panel, full size.
struct Shot {
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Resource> buffer;
    const uint8_t* bytes{};
    UINT64 room{};
    std::array<D3D12_PLACED_SUBRESOURCE_FOOTPRINT,3> foot{};
    std::array<bool,3> has{};
    std::atomic<bool> busy{};
};

struct Script { double at{}; ac6::padplan::Player player; bool told{}; };
std::vector<Script> parsePad(const std::string& text){
    std::vector<Script> out;
    for(size_t at=0;at<text.size();){
        const auto end=std::min(text.find('/',at),text.size());
        const auto part=text.substr(at,end-at);
        const auto cut=part.find('>');
        if(cut!=std::string::npos)
            if(const auto plan=ac6::padplan::parse(std::string_view(part).substr(cut+1)))
                out.push_back({atof(part.c_str()),ac6::padplan::Player(*plan)});
        at=end+1;
    }
    return out;
}
DWORD (WINAPI* padBefore)(DWORD,XINPUT_STATE*)=nullptr;
DWORD WINAPI scriptedPad(DWORD user,XINPUT_STATE* state);
decltype(&GetForegroundWindow) frontBefore=nullptr;
HWND WINAPI gameInFront();

// AC6VR_HEADSET_SHORT: the same display time always gives the same pose, however often it is asked for.
struct Rough {
    float length{},tremble{}; // of 1, radians
    bool anew{};
    static float roll(uint64_t t,uint64_t k){ // -1..1
        uint64_t x=t+k*0x9e3779b97f4a7c15ull;
        x=(x^(x>>30))*0xbf58476d1ce4e5b9ull;x=(x^(x>>27))*0x94d049bb133111ebull;x^=x>>31;
        return float(double(x>>11)/double(1ull<<52)-1);
    }
    XrQuaternionf apply(XrQuaternionf q,int64_t t) const {
        if(length<=0 && tremble<=0) return q;
        if(anew){
            const float x=roll(t,1)*tremble/2,y=roll(t,2)*tremble/2,z=roll(t,3)*tremble/2;
            q={q.x+q.w*x+q.y*z-q.z*y,q.y+q.w*y+q.z*x-q.x*z,q.z+q.w*z+q.x*y-q.y*x,q.w-q.x*x-q.y*y-q.z*z};
            const float n=1/std::sqrt(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w);
            q={q.x*n,q.y*n,q.z*n,q.w*n};
        }
        const float k=anew?1+length*roll(t,4):1-length;
        return {q.x*k,q.y*k,q.z*k,q.w*k};
    }
};
Rough roughness(const char* text){
    double length=0,degrees=0;
    const int n=sscanf_s(text,"%lf~%lf",&length,&degrees);
    return {float(n>0?std::clamp(length,0.,.00049):0),float(n>1?std::clamp(degrees,0.,1.)*.017453292:0),n>1};
}
struct Runtime {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> fence;
    std::atomic<uint64_t> value{};
    std::mutex eventLock;
    std::deque<XrSessionState> events;
    std::mutex askedLock;
    std::array<Asked,32> asked{};
    unsigned askedNext{};
    std::atomic<DWORD> loopThread{},drawThread{};
    int kept[2]{};                                    // frames in a row that began with this eye not given back
    std::map<std::string,XrPath> paths;
    std::map<uint64_t,XrPath> actionSpaces;
    std::map<std::pair<XrAction,XrPath>,std::string> controls;   // of the Index: action and hand -> its control
    Drive* drive{};
    HANDLE driveMap{};
    Drive driven;                                       // the last whole one, frame loop only
    uint32_t shotAsked{};
    std::vector<Phase> plan=parsePlan(setting("AC6VR_HEADSET_PLAN","75m:30"));
    const UINT size=UINT(std::clamp(atoi(setting("AC6VR_HEADSET_SIZE","2804").c_str()),64,8192));
    const bool tiles=setting("AC6VR_HEADSET_TILES","0")=="1";
    std::array<Reader,6> readers;
    const double shotEvery=atof(setting("AC6VR_HEADSET_SHOTS","0").c_str());
    const std::string loads=setting("AC6VR_HEADSET_LOAD","0");
    const double load=atof(loads.c_str()),loadJitter=loads.find(':')==loads.npos?0.:atof(loads.c_str()+loads.find(':')+1);
    Shot shot;
    const Rough rough=roughness(setting("AC6VR_HEADSET_SHORT","0").c_str());
    const UINT shotStep=UINT(std::clamp(atoi(setting("AC6VR_HEADSET_SHOT_STEP","4").c_str()),1,16));
    int64_t shotAt{};
    const std::string bursts=setting("AC6VR_HEADSET_BURST","0");
    HeadsetBurst burst{UINT(std::max(0,atoi(bursts.c_str()))),bursts.find(':')==bursts.npos?8u:UINT(std::max(1,atoi(bursts.c_str()+bursts.find(':')+1)))};
    std::string stem;
    std::mutex padLock;
    std::vector<Script> scripts=parsePad(setting("AC6VR_HEADSET_PAD",""));
    int64_t scriptStart{};
    DWORD packet{};
    std::atomic<unsigned> padReads{};
    HANDLE permit{};
    std::atomic<bool> running{};
    bool frame{},waited{},closing{};
    std::atomic<unsigned> phase{},violations{};
    unsigned frames{};
    std::atomic<int64_t> phaseStart{};
    int64_t origin{},slot{},opened=now();
    // A frame is waited for (ahead), then begun and ended (row). A layer in between (OFXR) waits for the next one on a thread
    // of its own before the last is ended: allowed, as long as that has begun.
    Row row,ahead;
    std::mutex frameLock;
    std::condition_variable begun;
    bool layered{};                                     // askedLayer(), for this instance
    const unsigned connection=broken().count+1;
    std::vector<Spell> hides=spells("AC6VR_HEADSET_HIDDEN"),repeats=spells("AC6VR_HEADSET_REPEAT");
    int64_t hiddenUntil{},toldDisplay{};                // frameLock
    unsigned repeating{},hiddenWaits{};
    std::atomic<unsigned> hiddenLayers{};
    // Is it time for one of them? Each happens once.
    Spell* due(std::vector<Spell>& list,int64_t at){
        if(!phaseStart) return nullptr;
        for(auto& s:list) if(!s.done && (!s.connection || s.connection==connection) && at-phaseStart>=int64_t(s.at*1e9)){s.done=true;return &s;}
        return nullptr;
    }
    std::atomic<bool> gone{};                           // this connection is over
    steamwait::Gate steam;                              // AC6VR_HEADSET_STEAM, frame loop only
    size_t hung{};                                      // of AC6VR_HEADSET_HANG
    // The next one when it is of this call and its time has come. One call at a time comes here: they take turns.
    void hang(char kind){
        static const auto list=[]{
            struct Hang{double at{},length{};char kind{};};
            std::vector<Hang> all;
            const auto text=setting("AC6VR_HEADSET_HANG","");
            for(size_t at=0;at<text.size();){
                const auto end=std::min(text.find(',',at),text.size());
                Hang h;
                if(sscanf_s(text.substr(at,end-at).c_str(),"%lf:%lf%c",&h.at,&h.length,&h.kind,1u)==3) all.push_back(h);
                at=end+1;
            }
            return all;
        }();
        if(hung>=list.size() || !phaseStart || list[hung].kind!=kind || now()-phaseStart<int64_t(list[hung].at*1e9)) return;
        const auto length=list[hung++].length;
        if(table) fprintf(table,"# hang %c %.1f s from frame %u\n",kind,length,frames);
        Sleep(DWORD(length*1000));
    }
    // From the frame loop. True: every call from now on says that the session is lost.
    bool breaks(){
        if(gone || !phaseStart) return gone && !leaving;
        const auto list=::breaks();
        const auto n=broken().count;
        if(n>=list.size() || now()-phaseStart<int64_t(list[n].at*1e9)) return false;
        const auto state=std::to_string(n+1)+":"+std::to_string(now()+int64_t(list[n].away*1e9));
        SetEnvironmentVariableA("AC6VR_HEADSET_BROKEN",state.c_str());
        if(table){fprintf(table,"# break %u kind=%c away=%.1f s from frame %u\n",n+1,list[n].kind,list[n].away,frames);fflush(table);}
        leaving=list[n].kind=='q';
        gone=true;
        if(leaving) tell({XR_SESSION_STATE_STOPPING,XR_SESSION_STATE_IDLE,XR_SESSION_STATE_EXITING});
        return !leaving;
    }
    std::atomic<bool> leaving{};
    double stallAt{},stallFor{};
    ComPtr<ID3D12Fence> gate;
    std::thread opener;                                 // lets the queue go on
    // Once, from the frame loop: everything the program submits after this waits for `opener`.
    void stall(){
        if(stallFor<=0 || !phaseStart || now()-phaseStart<int64_t(stallAt*1e9)) return;
        if(SUCCEEDED(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&gate))) && SUCCEEDED(queue->Wait(gate.Get(),1))){
            if(table) fprintf(table,"# stall %.1f s from frame %u\n",stallFor,frames);
            opener=std::thread([this,ms=DWORD(stallFor*1000)]{Sleep(ms);gate->Signal(1);});
        }
        stallFor=0;
    }

    std::mutex lock;
    std::condition_variable wake;
    std::deque<Row> pending;
    std::thread worker;
    bool stop{};
    FILE* table{};
    FILE* pixels{};

    // What reaches the hands, for the comparison with the log of the add-on ("Rumble: ...").
    std::atomic<unsigned> buzzes{};
    void buzz(const XrHapticActionInfo* to,const XrHapticVibration* v){
        if(!table || !to || ++buzzes>40000) return;
        const char hand=to->subactionPath==paths["/user/hand/right"]?'R':'L';
        if(v) fprintf(table,"# haptic %c amplitude=%.3f hz=%.0f ms=%lld at=%llu\n",hand,v->amplitude,v->frequency,(long long)(v->duration/1000000),GetTickCount64());
        else {fprintf(table,"# haptic %c stop at=%llu\n",hand,GetTickCount64());fflush(table);}
    }
    void violate(const char* what){
        if(++violations<=20 && table){fprintf(table,"# violation frame=%u %s\n",frames,what);fflush(table);}
    }
    void open(){
        char module[MAX_PATH]{};
        HMODULE self{};
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(&now),&self);
        GetModuleFileNameA(self,module,MAX_PATH);
        std::string folder=module;
        folder.resize(folder.find_last_of("\\/")+1);
        folder=setting("AC6VR_HEADSET_LOG",folder.c_str());
        if(!folder.empty() && folder.back()!='\\' && folder.back()!='/') folder+='\\';
        SYSTEMTIME t;
        GetLocalTime(&t);
        char name[96];
        sprintf_s(name,"pace-%04u%02u%02u-%02u%02u%02u-%lu",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,GetCurrentProcessId());
        stem=folder+name;
        fopen_s(&table,(folder+name+".tsv").c_str(),"w");
        if(tiles) fopen_s(&pixels,(folder+name+".tiles").c_str(),"wb");
        if(!table) return;
        fprintf(table,"# size=%u tiles=%d plan=%s\n",size,tiles,setting("AC6VR_HEADSET_PLAN","75m:30").c_str());
        fprintf(table,"# connection=%u layer_in_between=%d\n",connection,int(layered));
        steam.set(setting("AC6VR_HEADSET_STEAM","").c_str());
        if(steam) fprintf(table,"# late frames wait as with SteamVR: %s\n",setting("AC6VR_HEADSET_STEAM","").c_str());
        if(sscanf_s(setting("AC6VR_HEADSET_STALL","").c_str(),"%lf:%lf",&stallAt,&stallFor)!=2) stallFor=0;
        fprintf(table,"index\tphase\thz\tmoving\tslot\tkind\twait_in\twait_out\tacquired\tend\tleft_done\tright_done\tdone\tdisplay\tshot\tserial\tmeant\tasked\n");
        if(!setting("AC6VR_HEADSET_PAD","").empty()) hookPad();
        if(setting("AC6VR_HEADSET_DRIVE","0")=="1") openDrive();
        fflush(table);
    }
    void openDrive(){
        const auto name=L"Local\\AC6VR.TestHeadset."+std::to_wstring(GetCurrentProcessId());
        driveMap=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(Drive),name.c_str());
        drive=driveMap?static_cast<Drive*>(MapViewOfFile(driveMap,FILE_MAP_ALL_ACCESS,0,0,sizeof(Drive))):nullptr;
        bool front=false;
        if(drive){
            drive->size=sizeof(Drive);
            drive->magic=driveMagic;
            const auto fn=reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetForegroundWindow"));
            const auto ready=MH_Initialize();
            front=setting("AC6VR_BACKGROUND","0")=="1" && fn && (ready==MH_OK || ready==MH_ERROR_ALREADY_INITIALIZED) &&
                MH_CreateHook(fn,reinterpret_cast<void*>(&gameInFront),reinterpret_cast<void**>(&frontBefore))==MH_OK &&
                MH_EnableHook(fn)==MH_OK;
        }
        fprintf(table,"# drive=%d front=%d\n",drive!=nullptr,front);
    }
    // Frame loop, once a frame. A half-written one is left for the next frame.
    void readDrive(){
        if(!drive) return;
        for(int i=0;i<8;++i){
            const auto before=*const_cast<volatile uint32_t*>(&drive->serial);
            std::atomic_thread_fence(std::memory_order_acquire);
            Drive copy=*drive;
            std::atomic_thread_fence(std::memory_order_acquire);
            if((before&1) || before!=*const_cast<volatile uint32_t*>(&drive->serial)) continue;
            driven=copy;
            break;
        }
        drive->frames=frames;
        if(driven.flags&2) close();
        if(const bool over=(driven.flags&8)!=0;std::exchange(away,over)!=over) tell({over?XR_SESSION_STATE_VISIBLE:XR_SESSION_STATE_FOCUSED});
    }
    bool away{};                // the hands belong to the dashboard, then
    // What this action reads now. Without the tool: nothing touched.
    XrVector2f control(const XrActionStateGetInfo* get,XrBool32& active){
        active=XR_TRUE;
        if(!drive) return {};
        if(away || noControllers()){active=XR_FALSE;return {};}
        auto found=controls.find({get->action,get->subactionPath});
        if(found==controls.end()) found=controls.find({get->action,XR_NULL_PATH});
        active=found!=controls.end();
        if(!active) return {};
        const auto& name=found->second;
        const auto& h=driven.hand[name.rfind("/user/hand/right",0)==0];
        const auto ends=[&](const char* tail){return name.size()>strlen(tail) && !name.compare(name.size()-strlen(tail),strlen(tail),tail);};
        if(ends("/thumbstick")) return {h.stick[0],h.stick[1]};
        const float value=ends("/trigger/value")?h.trigger:ends("/squeeze/force")?h.force:ends("/a/click")?float(h.buttons&1):
            ends("/b/click")?float(h.buttons>>1&1):ends("/thumbstick/click")?float(h.buttons>>2&1):ends("/trackpad/force")?float(h.buttons>>3&1):0.f;
        return {value,0};
    }
    void hookPad(){
        const auto module=LoadLibraryW(L"xinput9_1_0.dll");
        const auto fn=module?reinterpret_cast<void*>(GetProcAddress(module,"XInputGetState")):nullptr;
        const bool ok=!scripts.empty() && fn && (MH_Initialize()==MH_OK) &&
            MH_CreateHook(fn,reinterpret_cast<void*>(&scriptedPad),reinterpret_cast<void**>(&padBefore))==MH_OK && MH_EnableHook(fn)==MH_OK;
        fprintf(table,"# pad scripts=%zu hooked=%d\n",scripts.size(),ok);
    }
    // The step in effect now; false = the controller is as absent as before.
    bool pad(XINPUT_STATE& state){
        std::lock_guard hold(padLock);
        if(!scriptStart) return false;
        const auto ms=uint64_t((now()-scriptStart)/1'000'000);
        for(auto& s:scripts){
            if(double(ms)<s.at*1000) continue;
            if(!s.player.started()) s.player.start(ms);
            const auto i=s.player.at(ms);
            if(i>=s.player.plan().count) continue;
            const auto& step=s.player.plan().steps[i];
            state={};
            state.dwPacketNumber=++packet;
            if(step.kind==ac6::padplan::Kind::pad){
                const auto& p=step.pad;
                state.Gamepad={p.buttons,p.lt,p.rt,p.lx,p.ly,p.rx,p.ry};
            }
            ++padReads;
            return true;
        }
        return false;
    }
    // The GPU's own finish times. One thread, in order.
    void follow(){
        const HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        auto reached=[&](uint64_t v){
            if(!v) return int64_t{};
            if(fence->GetCompletedValue()<v){
                fence->SetEventOnCompletion(v,event);
                if(WaitForSingleObject(event,5000)!=WAIT_OBJECT_0) return int64_t{-1};
            }
            return now();
        };
        for(;;){
            Row r;
            {
                std::unique_lock hold(lock);
                wake.wait(hold,[&]{return stop || !pending.empty();});
                if(pending.empty()) break;
                r=pending.front();
                pending.pop_front();
            }
            r.leftDone=reached(r.leftValue);
            r.rightDone=reached(r.rightValue);
            r.done=reached(r.value);
            if(r.reader>=0){
                store(r);
                readers[r.reader].busy=false;
            }
            if(r.shot){
                save(r);
                shot.busy=false;
            }
            if(table){
                fprintf(table,"%u\t%u\t%.3f\t%d\t%lld\t%d\t%lld\t%lld\t%lld\t%lld\t%lld\t%lld\t%lld\t%lld\t%d\t%u\t%lld\t%lld\n",r.index,r.phase,
                        r.period?1e9/r.period:0.,plan[r.phase].moving,r.slot,r.kind,r.waitIn,r.waitOut,r.acquired,r.end,
                        r.leftDone,r.rightDone,r.done,r.display,r.shot,r.serial,r.meant,r.asked);
                if(r.index%64==0) fflush(table);
            }
        }
        CloseHandle(event);
    }
    void store(const Row& r){
        if(!pixels || !readers[r.reader].bytes) return;
        // frame index, then mean R G B of each tile of the left and the right eye
        std::array<float,2*tileCount*3> mean{};
        for(int t=0;t<2*tileCount;++t){
            const auto* from=readers[r.reader].bytes+size_t(t)*tileRow*tilePixels;
            unsigned sum[3]{};
            for(int y=0;y<tilePixels;++y) for(int x=0;x<tilePixels;++x)
                for(int c=0;c<3;++c) sum[c]+=from[y*tileRow+x*4+c];
            for(int c=0;c<3;++c) mean[t*3+c]=float(sum[c])/(tilePixels*tilePixels);
        }
        fwrite(&r.index,4,1,pixels);
        fwrite(mean.data(),4,mean.size(),pixels);
    }
    bool prepareReaders(){
        if(!tiles) return true;
        for(auto& r:readers){
            D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
            D3D12_RESOURCE_DESC d{};
            d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
            d.Width=UINT64(2)*tileCount*tileRow*tilePixels;
            d.Height=d.DepthOrArraySize=d.MipLevels=1;
            d.Height=d.SampleDesc.Count=1;
            d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            void* at{};
            if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&r.buffer))) ||
               FAILED(r.buffer->Map(0,nullptr,&at)) ||
               FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&r.allocator))) ||
               FAILED(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,r.allocator.Get(),nullptr,IID_PPV_ARGS(&r.list))) ||
               FAILED(r.list->Close())) return false;
            r.bytes=static_cast<const uint8_t*>(at);
        }
        return true;
    }
    // The eye images are back in RENDER_TARGET when they are released.
    int sample(const Chain* eye[2]){
        for(int i=0;i<int(readers.size());++i){
            auto& r=readers[i];
            if(!r.buffer || r.busy) continue;
            if(FAILED(r.allocator->Reset()) || FAILED(r.list->Reset(r.allocator.Get(),nullptr))) return -1;
            for(int e=0;e<2;++e){
                auto* image=eye[e]->images[eye[e]->last].Get();
                D3D12_RESOURCE_BARRIER b{};
                b.Transition={image,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};
                r.list->ResourceBarrier(1,&b);
                for(int t=0;t<tileCount;++t){
                    const UINT x=(2*(t%tilesAcross)+1)*eye[e]->width/(2*tilesAcross)-tilePixels/2;
                    const UINT y=(2*(t/tilesAcross)+1)*eye[e]->height/(2*tilesAcross)-tilePixels/2;
                    D3D12_TEXTURE_COPY_LOCATION from{image},to{r.buffer.Get()};
                    from.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                    to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                    to.PlacedFootprint={UINT64(e*tileCount+t)*tileRow*tilePixels,{eye[e]->format,tilePixels,tilePixels,1,tileRow}};
                    const D3D12_BOX box{x,y,0,x+tilePixels,y+tilePixels,1};
                    r.list->CopyTextureRegion(&to,0,0,0,&from,&box);
                }
                std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
                r.list->ResourceBarrier(1,&b);
            }
            if(FAILED(r.list->Close())) return -1;
            ID3D12CommandList* lists[]{r.list.Get()};
            queue->ExecuteCommandLists(1,lists);
            r.busy=true;
            return i;
        }
        return -1;
    }
    bool photograph(const Chain* left,const Chain* right,const Chain* panel){
        const bool wanted=drive && driven.shot!=shotAsked;
        if(shot.busy || (!wanted && (shotEvery<=0 || now()-shotAt<int64_t(shotEvery*1e9)))) return false;
        const std::array<const Chain*,3> from{left,right,panel};
        UINT64 need=0;
        for(int i=0;i<3;++i){
            shot.has[i]=from[i]!=nullptr;
            if(!from[i]) continue;
            const auto d=from[i]->images[0]->GetDesc();
            UINT64 bytes=0;
            device->GetCopyableFootprints(&d,0,1,need,&shot.foot[i],nullptr,nullptr,&bytes);
            need=(need+bytes+0xFFFF)&~UINT64(0xFFFF);
        }
        if(!need) return false;
        if(need>shot.room){
            shot.bytes=nullptr;
            shot.buffer.Reset();
            D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
            D3D12_RESOURCE_DESC d{};
            d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
            d.Width=need;
            d.Height=d.DepthOrArraySize=d.MipLevels=1;
            d.SampleDesc.Count=1;
            d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            void* at{};
            if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&shot.buffer))) ||
               FAILED(shot.buffer->Map(0,nullptr,&at))) return false;
            shot.bytes=static_cast<const uint8_t*>(at);
            shot.room=need;
        }
        if(!shot.list){
            if(FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&shot.allocator))) ||
               FAILED(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,shot.allocator.Get(),nullptr,IID_PPV_ARGS(&shot.list)))) return false;
        }else if(FAILED(shot.allocator->Reset()) || FAILED(shot.list->Reset(shot.allocator.Get(),nullptr))) return false;
        for(int i=0;i<3;++i) if(from[i]){
            auto* image=from[i]->images[from[i]->last].Get();
            D3D12_RESOURCE_BARRIER b{};
            b.Transition={image,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};
            shot.list->ResourceBarrier(1,&b);
            D3D12_TEXTURE_COPY_LOCATION source{image},to{shot.buffer.Get()};
            source.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            to.PlacedFootprint=shot.foot[i];
            shot.list->CopyTextureRegion(&to,0,0,0,&source,nullptr);
            std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
            shot.list->ResourceBarrier(1,&b);
        }
        if(FAILED(shot.list->Close())) return false;
        ID3D12CommandList* lists[]{shot.list.Get()};
        queue->ExecuteCommandLists(1,lists);
        shot.busy=true;
        shotAt=now();
        if(drive) shotAsked=driven.shot;
        return true;
    }
    void save(const Row& r){
        for(int i=0;i<3;++i) if(shot.has[i] && shot.bytes){
            const auto& f=shot.foot[i];
            const UINT w=f.Footprint.Width/shotStep,h=f.Footprint.Height/shotStep;
            std::vector<uint8_t> out(size_t(w)*h*3);
            for(UINT y=0;y<h;++y) for(UINT x=0;x<w;++x)
                memcpy(&out[(size_t(y)*w+x)*3],shot.bytes+f.Offset+size_t(y)*shotStep*f.Footprint.RowPitch+size_t(x)*shotStep*4,3);
            char name[48];
            sprintf_s(name,"-%06u-%s.ppm",r.index,i==2?"panel":i?"R":"L");
            FILE* file{};
            if(fopen_s(&file,(stem+name).c_str(),"wb") || !file) continue;
            fprintf(file,"P6\n%u %u\n255\n",w,h);
            fwrite(out.data(),1,out.size(),file);
            fclose(file);
        }
        if(drive) ++drive->shots;
    }
    void finish(){
        if(padBefore || frontBefore){
            MH_DisableHook(MH_ALL_HOOKS);
            Sleep(50);      // the loader unloads this file now: let the game's threads leave the two functions
        }
        {
            std::lock_guard hold(lock);
            stop=true;
        }
        wake.notify_all();
        if(worker.joinable()) worker.join();
        burst.finish();
        if(opener.joinable()) opener.join();
        if(table) fclose(table);
        if(pixels) fclose(pixels);
        table=pixels=nullptr;
        if(permit) CloseHandle(permit);
        permit=nullptr;
        if(drive) UnmapViewOfFile(drive);
        if(driveMap) CloseHandle(driveMap);
        drive=nullptr;driveMap=nullptr;
    }
    // Only this process's own game window, the way the add-on ends a mock run.
    void close(){
        if(closing) return;
        closing=true;
        if(table){fprintf(table,"# plan finished, violations=%u pad_reads=%u\n",violations.load(),padReads.load());fflush(table);}
        // A program without that window (AC6VRSeat) is told through the session.
        const bool none=EnumWindows([](HWND h,LPARAM) -> BOOL {
            DWORD pid=0;
            wchar_t name[64]{};
            GetWindowThreadProcessId(h,&pid);
            GetClassNameW(h,name,64);
            if(pid!=GetCurrentProcessId() || wcscmp(name,L"ARMORED CORE VI FIRES OF RUBICON")) return TRUE;
            PostMessageW(h,WM_CLOSE,0,0);
            return FALSE;
        },0)!=FALSE;
        if(none) tell({XR_SESSION_STATE_EXITING});
    }
    void tell(std::initializer_list<XrSessionState> states){
        std::lock_guard hold(eventLock);
        events.insert(events.end(),states);
    }
    void ask(int64_t display,const XrQuaternionf& turn){
        std::lock_guard hold(askedLock);
        asked[askedNext++%asked.size()]={display,now(),turn};
    }
    // The newest question this pose answers.
    Asked source(const XrQuaternionf& q){
        std::lock_guard hold(askedLock);
        for(unsigned i=0;i<asked.size() && i<askedNext;++i){
            const auto& a=asked[(askedNext-1-i)%asked.size()];
            // Component by component: a dot product of floats is off by more than one frame of a slow head.
            const float s=q.x*a.turn.x+q.y*a.turn.y+q.z*a.turn.z+q.w*a.turn.w<0?-1.f:1.f;
            if(std::abs(q.x-s*a.turn.x)<2e-6f && std::abs(q.y-s*a.turn.y)<2e-6f && std::abs(q.z-s*a.turn.z)<2e-6f &&
               std::abs(q.w-s*a.turn.w)<2e-6f) return a;
        }
        return {};
    }
}* rt;

DWORD WINAPI scriptedPad(DWORD user,XINPUT_STATE* state){
    if(!user && state && rt && rt->pad(*state)) return ERROR_SUCCESS;
    return padBefore(user,state);
}
// Asked in place of user32 by the whole process while the tool drives. The game, the boot
// module and the add-on hear what the boot module already tells the game in a background run;
// everybody else (window placing, focus given back) hears the truth.
HWND WINAPI gameInFront(){
    HMODULE from{};
    wchar_t name[MAX_PATH]{};
    if(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          static_cast<LPCWSTR>(_ReturnAddress()),&from) && GetModuleFileNameW(from,name,MAX_PATH)){
        const auto* base=wcsrchr(name,L'\\');
        base=base?base+1:name;
        if(!_wcsicmp(base,L"armoredcore6.exe") || !_wcsicmp(base,L"AC6VR.addon64") || !_wcsicmp(base,L"AC6VRBoot.dll")){
            static std::atomic<HWND> game{};
            if(!game || !IsWindow(game)) EnumWindows([](HWND h,LPARAM) -> BOOL {
                DWORD pid=0;
                wchar_t text[64]{};
                GetWindowThreadProcessId(h,&pid);
                GetClassNameW(h,text,64);
                if(pid!=GetCurrentProcessId() || wcscmp(text,L"ARMORED CORE VI FIRES OF RUBICON")) return TRUE;
                game=h;
                return FALSE;
            },0);
            if(game) return game;
        }
    }
    return frontBefore();
}
Chain& chain(XrSwapchain h){return *reinterpret_cast<Chain*>(h);}
const XrInstance theInstance=reinterpret_cast<XrInstance>(uintptr_t(0x11));
const XrSession theSession=reinterpret_cast<XrSession>(uintptr_t(0x12));
constexpr uint64_t localSpace=1,viewSpace=2;

XrPosef headAt(int64_t t,bool moving){
    XrPosef p{{0,0,0,1},{0,0,0}};
    if(rt->drive && (rt->driven.flags&1)){
        const auto* h=rt->driven.head;
        return {{h[3],h[4],h[5],h[6]},{h[0],h[1],h[2]}};
    }
    if(!moving) return p;
    // Looking left and right 25 degrees, 4 s a round (peak about 40 deg/s),
    // with a glance up and down and the lean that comes with it.
    const double s=double(t%4'000'000'000)/4e9*6.283185307179586;
    const float yaw=float(.4363*std::sin(s)),pitch=float(.10*std::sin(2*s));
    const float cy=std::cos(yaw/2),sy=std::sin(yaw/2),cp=std::cos(pitch/2),sp=std::sin(pitch/2);
    p.orientation={cy*sp,sy*cp,-sy*sp,cy*cp};
    p.position={float(-.08*std::sin(s)),float(.015*std::sin(2*s)),float(-.03*std::sin(s)*std::sin(s))};
    return p;
}
XrPosef head(int64_t t,bool moving){
    XrPosef p=headAt(t,moving);
    p.orientation=rt->rough.apply(p.orientation,t);
    return p;
}
XrVector3f turn(const XrQuaternionf& q,const XrVector3f& v){
    const XrVector3f c{q.y*v.z-q.z*v.y+q.w*v.x,q.z*v.x-q.x*v.z+q.w*v.y,q.x*v.y-q.y*v.x+q.w*v.z};
    return {v.x+2*(q.y*c.z-q.z*c.y),v.y+2*(q.z*c.x-q.x*c.z),v.z+2*(q.x*c.y-q.y*c.x)};
}

#define API(name) XrResult XRAPI_CALL name
API(createInstance)(const XrInstanceCreateInfo*,XrInstance* out){
    if(rt) return XR_ERROR_LIMIT_REACHED;
    const auto kind=away();
    if(kind && kind!='h') return XR_ERROR_RUNTIME_UNAVAILABLE;
    rt=new Runtime;
    rt->layered=askedLayer();
    if(!kind) rt->open();
    *out=theInstance;
    return XR_SUCCESS;
}
API(destroyInstance)(XrInstance){
    if(!rt) return XR_ERROR_HANDLE_INVALID;
    rt->finish();
    delete rt;
    rt=nullptr;
    return XR_SUCCESS;
}
API(instanceProperties)(XrInstance,XrInstanceProperties* p){
    p->runtimeVersion=XR_MAKE_VERSION(1,0,0);
    strcpy_s(p->runtimeName,"AC6VR paced test runtime");
    return XR_SUCCESS;
}
API(extensions)(const char*,uint32_t cap,uint32_t* n,XrExtensionProperties* p){
    const char* names[]{XR_KHR_D3D12_ENABLE_EXTENSION_NAME,"XR_KHR_win32_convert_performance_counter_time"};
    *n=2;
    for(uint32_t i=0;i<cap && i<2;++i){
        strcpy_s(p[i].extensionName,names[i]);
        p[i].extensionVersion=1;
    }
    return XR_SUCCESS;
}
// This runtime's clock is the performance counter in nanoseconds.
API(counterToTime)(XrInstance,const LARGE_INTEGER* c,XrTime* t){
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    *t=c->QuadPart/f.QuadPart*1'000'000'000+c->QuadPart%f.QuadPart*1'000'000'000/f.QuadPart;
    return XR_SUCCESS;
}
API(timeToCounter)(XrInstance,XrTime t,LARGE_INTEGER* c){
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    c->QuadPart=t/1'000'000'000*f.QuadPart+t%1'000'000'000*f.QuadPart/1'000'000'000;
    return XR_SUCCESS;
}
API(getSystem)(XrInstance,const XrSystemGetInfo*,XrSystemId* p){
    if(away()) return XR_ERROR_FORM_FACTOR_UNAVAILABLE;
    *p=1;
    return XR_SUCCESS;
}
API(requirements)(XrInstance,XrSystemId,XrGraphicsRequirementsD3D12KHR* p){
    // The adapter the game's own device lives on: the first one.
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter1> adapter;
    DXGI_ADAPTER_DESC1 d{};
    if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || FAILED(factory->EnumAdapters1(0,&adapter)) ||
       FAILED(adapter->GetDesc1(&d))) return XR_ERROR_RUNTIME_FAILURE;
    p->adapterLuid=d.AdapterLuid;
    p->minFeatureLevel=D3D_FEATURE_LEVEL_11_0;
    return XR_SUCCESS;
}
API(createSession)(XrInstance,const XrSessionCreateInfo* info,XrSession* out){
    auto* b=static_cast<const XrGraphicsBindingD3D12KHR*>(info->next);
    if(!b || b->type!=XR_TYPE_GRAPHICS_BINDING_D3D12_KHR || !b->device || !b->queue) return XR_ERROR_GRAPHICS_DEVICE_INVALID;
    rt->device=b->device;
    rt->queue=b->queue;
    if(FAILED(rt->device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&rt->fence))) || !rt->prepareReaders())
        return XR_ERROR_RUNTIME_FAILURE;
    rt->worker=std::thread([]{rt->follow();});
    rt->tell({XR_SESSION_STATE_IDLE,XR_SESSION_STATE_READY});
    // What the launcher's window grants with F8: this run has no such window.
    rt->permit=CreateEventW(nullptr,TRUE,TRUE,(L"Local\\AC6VR.Mission."+std::to_wstring(GetCurrentProcessId())).c_str());
    *out=theSession;
    return XR_SUCCESS;
}
API(destroySession)(XrSession){return XR_SUCCESS;}
API(pollEvent)(XrInstance,XrEventDataBuffer* p){
    std::lock_guard hold(rt->eventLock);
    if(rt->events.empty()) return XR_EVENT_UNAVAILABLE;
    XrEventDataSessionStateChanged e{XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED};
    e.session=theSession;
    e.state=rt->events.front();
    e.time=now();
    rt->events.pop_front();
    memcpy(p,&e,sizeof(e));
    return XR_SUCCESS;
}
API(beginSession)(XrSession,const XrSessionBeginInfo*){
    rt->running=true;
    rt->tell({XR_SESSION_STATE_SYNCHRONIZED,XR_SESSION_STATE_VISIBLE,XR_SESSION_STATE_FOCUSED});
    return XR_SUCCESS;
}
API(endSession)(XrSession){rt->running=false;return XR_SUCCESS;}
API(createReferenceSpace)(XrSession,const XrReferenceSpaceCreateInfo* info,XrSpace* p){
    *p=reinterpret_cast<XrSpace>(info->referenceSpaceType==XR_REFERENCE_SPACE_TYPE_VIEW?viewSpace:localSpace);
    return XR_SUCCESS;
}
API(createActionSpace)(XrSession,const XrActionSpaceCreateInfo* info,XrSpace* p){
    const uint64_t id=16+rt->actionSpaces.size();
    rt->actionSpaces[id]=info->subactionPath;
    *p=reinterpret_cast<XrSpace>(id);
    return XR_SUCCESS;
}
API(destroySpace)(XrSpace){return XR_SUCCESS;}
API(stringToPath)(XrInstance,const char* text,XrPath* p){
    *p=rt->paths.try_emplace(text,XrPath(rt->paths.size()+1)).first->second;
    return XR_SUCCESS;
}
API(createActionSet)(XrInstance,const XrActionSetCreateInfo*,XrActionSet* p){*p=reinterpret_cast<XrActionSet>(uintptr_t(0x20));return XR_SUCCESS;}
API(destroyActionSet)(XrActionSet){return XR_SUCCESS;}
API(createAction)(XrActionSet,const XrActionCreateInfo*,XrAction* p){
    static uintptr_t next=0x100;
    *p=reinterpret_cast<XrAction>(++next);
    return XR_SUCCESS;
}
API(pathToString)(XrInstance,XrPath path,uint32_t room,uint32_t* n,char* out){
    for(const auto& [text,id]:rt->paths) if(id==path){
        *n=uint32_t(text.size()+1);
        if(!room) return XR_SUCCESS;
        return room<*n || strcpy_s(out,room,text.c_str())?XR_ERROR_SIZE_INSUFFICIENT:XR_SUCCESS;
    }
    return XR_ERROR_PATH_INVALID;
}
constexpr char indexProfile[]="/interaction_profiles/valve/index_controller";
API(profile)(XrSession,XrPath,XrInteractionProfileState* p){
    p->interactionProfile=XR_NULL_PATH;
    if(const auto found=rt->paths.find(indexProfile);rt->drive && !noControllers() && found!=rt->paths.end()) p->interactionProfile=found->second;
    return XR_SUCCESS;
}
API(suggest)(XrInstance,const XrInteractionProfileSuggestedBinding* info){
    if(info->interactionProfile!=rt->paths[indexProfile]) return XR_SUCCESS;
    rt->controls.clear();
    for(uint32_t i=0;i<info->countSuggestedBindings;++i){
        const auto& b=info->suggestedBindings[i];
        for(const auto& [text,id]:rt->paths) if(id==b.binding){
            const bool right=text.rfind("/user/hand/right",0)==0;
            rt->controls[{b.action,rt->paths[right?"/user/hand/right":"/user/hand/left"]}]=text;
            // Asked without a hand (the centring stick).
            if(right || !rt->controls.count({b.action,XR_NULL_PATH})) rt->controls[{b.action,XR_NULL_PATH}]=text;
            break;
        }
    }
    return XR_SUCCESS;
}
API(attach)(XrSession,const XrSessionActionSetsAttachInfo*){return XR_SUCCESS;}
API(syncActions)(XrSession,const XrActionsSyncInfo*){std::lock_guard hold(rt->eventLock);return rt->events.empty()?XR_SUCCESS:XR_SESSION_NOT_FOCUSED;}
// Both hands rest beside the levers and touch nothing.
API(statePose)(XrSession,const XrActionStateGetInfo*,XrActionStatePose* p){p->isActive=noControllers()?XR_FALSE:XR_TRUE;return XR_SUCCESS;}
API(stateFloat)(XrSession,const XrActionStateGetInfo* get,XrActionStateFloat* p){
    p->currentState=rt->control(get,p->isActive).x;p->changedSinceLastSync=XR_FALSE;p->lastChangeTime=0;return XR_SUCCESS;
}
API(stateBoolean)(XrSession,const XrActionStateGetInfo* get,XrActionStateBoolean* p){
    p->currentState=rt->control(get,p->isActive).x>.5f;p->changedSinceLastSync=XR_FALSE;p->lastChangeTime=0;return XR_SUCCESS;
}
API(stateVector)(XrSession,const XrActionStateGetInfo* get,XrActionStateVector2f* p){
    p->currentState=rt->control(get,p->isActive);p->changedSinceLastSync=XR_FALSE;p->lastChangeTime=0;return XR_SUCCESS;
}
API(haptic)(XrSession,const XrHapticActionInfo* to,const XrHapticBaseHeader* v){rt->buzz(to,reinterpret_cast<const XrHapticVibration*>(v));return XR_SUCCESS;}
API(stopHaptic)(XrSession,const XrHapticActionInfo* to){rt->buzz(to,nullptr);return XR_SUCCESS;}
API(locateSpace)(XrSpace which,XrSpace,XrTime time,XrSpaceLocation* p){
    p->locationFlags=15;
    const auto id=reinterpret_cast<uint64_t>(which);
    if(const auto hand=rt->actionSpaces.find(id);hand!=rt->actionSpaces.end() && noControllers()) p->locationFlags=0;
    else if(hand!=rt->actionSpaces.end())
        if(const auto& h=rt->driven.hand[hand->second!=rt->paths["/user/hand/left"]];rt->drive && h.tracked){
            p->pose={{h.turn[0],h.turn[1],h.turn[2],h.turn[3]},{h.at[0],h.at[1],h.at[2]}};
            if(h.tracked==2) p->locationFlags=0;    // out of the sight of the cameras; its buttons and its grip go on
        }else p->pose={{0,0,0,1},{hand->second==rt->paths["/user/hand/left"]?-.16f:.16f,-.62f,-.18f}};
    else p->pose=id==viewSpace?head(time,rt->plan[rt->phase].moving):XrPosef{{0,0,0,1},{0,0,0}};
    return XR_SUCCESS;
}
API(viewSizes)(XrInstance,XrSystemId,XrViewConfigurationType,uint32_t cap,uint32_t* n,XrViewConfigurationView* v){
    *n=2;
    for(uint32_t i=0;i<cap && i<2;++i){
        v[i].recommendedImageRectWidth=v[i].recommendedImageRectHeight=rt->size;
        v[i].maxImageRectWidth=v[i].maxImageRectHeight=8192;
        v[i].recommendedSwapchainSampleCount=v[i].maxSwapchainSampleCount=1;
    }
    return XR_SUCCESS;
}
API(formats)(XrSession,uint32_t cap,uint32_t* n,int64_t* f){
    *n=1;
    if(cap) f[0]=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    return XR_SUCCESS;
}
// The layer that makes pictures of its own between the program's (src/frame_layer.hpp).
bool between(){return rt && rt->layered;}
API(viewConfigurations)(XrInstance,XrSystemId,uint32_t cap,uint32_t* n,XrViewConfigurationType* t){
    *n=1;
    if(cap) t[0]=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    return XR_SUCCESS;
}
API(viewConfiguration)(XrInstance,XrSystemId,XrViewConfigurationType t,XrViewConfigurationProperties* p){
    p->viewConfigurationType=t;
    p->fovMutable=XR_FALSE;
    return XR_SUCCESS;
}
API(blendModes)(XrInstance,XrSystemId,XrViewConfigurationType,uint32_t cap,uint32_t* n,XrEnvironmentBlendMode* m){
    *n=1;
    if(cap) m[0]=XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    return XR_SUCCESS;
}
API(systemProperties)(XrInstance,XrSystemId id,XrSystemProperties* p){
    p->systemId=id;
    p->vendorId=0;
    strcpy_s(p->systemName,"AC6VR test headset");
    p->graphicsProperties={8192,8192,16};
    p->trackingProperties={XR_TRUE,XR_TRUE};
    return XR_SUCCESS;
}
API(createSwapchain)(XrSession,const XrSwapchainCreateInfo* info,XrSwapchain* p){
    auto c=std::make_unique<Chain>();
    c->width=info->width;
    c->height=info->height;
    c->format=DXGI_FORMAT(info->format);
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC d{};
    d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width=info->width;
    d.Height=info->height;
    d.DepthOrArraySize=UINT16(std::max(1u,info->arraySize));
    d.MipLevels=UINT16(std::max(1u,info->mipCount));
    d.SampleDesc.Count=1;
    d.Format=c->format;
    d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    if(info->usageFlags&(XR_SWAPCHAIN_USAGE_UNORDERED_ACCESS_BIT|XR_SWAPCHAIN_USAGE_MUTABLE_FORMAT_BIT)){
        // An sRGB picture cannot be written by a compute shader: like SteamVR's, it is one without a type then.
        if(d.Format==DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || d.Format==DXGI_FORMAT_R8G8B8A8_UNORM) d.Format=DXGI_FORMAT_R8G8B8A8_TYPELESS;
        if(info->usageFlags&XR_SWAPCHAIN_USAGE_UNORDERED_ACCESS_BIT) d.Flags|=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    }
    if(rt->table) fprintf(rt->table,"# swapchain %ux%u format=%d usage=%llx array=%u\n",info->width,info->height,int(c->format),static_cast<unsigned long long>(info->usageFlags),unsigned(d.DepthOrArraySize));
    c->images.resize(3);
    for(auto& image:c->images)
        if(FAILED(rt->device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&image))))
            return XR_ERROR_RUNTIME_FAILURE;
    *p=reinterpret_cast<XrSwapchain>(c.release());
    return XR_SUCCESS;
}
API(destroySwapchain)(XrSwapchain h){delete &chain(h);return XR_SUCCESS;}
API(swapchainImages)(XrSwapchain h,uint32_t cap,uint32_t* n,XrSwapchainImageBaseHeader* p){
    auto& c=chain(h);
    *n=uint32_t(c.images.size());
    for(uint32_t i=0;i<cap && i<*n;++i) reinterpret_cast<XrSwapchainImageD3D12KHR*>(p)[i].texture=c.images[i].Get();
    return XR_SUCCESS;
}
API(acquire)(XrSwapchain h,const XrSwapchainImageAcquireInfo*,uint32_t* p){
    auto& c=chain(h);
    if(c.held!=UINT32_MAX) return XR_ERROR_CALL_ORDER_INVALID;
    // Queued so far: before the first image the game's own left picture, before
    // the second one also our left copy and the right picture.
    // On another thread than the frame loop's these belong to no frame here.
    if(std::lock_guard hold(rt->frameLock);rt->loopThread==GetCurrentThreadId() && ++rt->row.acquires<=2){
        auto& r=rt->row;
        if(r.acquires==1) r.acquired=now();
        auto& value=r.acquires==1?r.leftValue:r.rightValue;
        value=++rt->value;
        rt->queue->Signal(rt->fence.Get(),value);
    }
    rt->drawThread=GetCurrentThreadId();
    c.held=*p=c.next;
    c.next=(c.next+1)%uint32_t(c.images.size());
    c.waited=false;
    return XR_SUCCESS;
}
API(waitImage)(XrSwapchain h,const XrSwapchainImageWaitInfo*){chain(h).waited=true;return XR_SUCCESS;}
API(release)(XrSwapchain h,const XrSwapchainImageReleaseInfo*){
    auto& c=chain(h);
    if(c.held==UINT32_MAX || !c.waited) return XR_ERROR_CALL_ORDER_INVALID;
    c.last=c.held;
    c.held=UINT32_MAX;
    ++c.serial;
    return XR_SUCCESS;
}
// The frame for slot n is shown at origin+n*period. The application is let go
// one period and 3 ms ahead of that, like SteamVR's running start. A frame that
// comes late starts at once, for the newest slot whose start has passed.
API(waitFrame)(XrSession,const XrFrameWaitInfo*,XrFrameState* fs){
    rt->hang('w');
    if(rt->breaks()) return XR_ERROR_SESSION_LOST;
    if(!rt->running) return XR_ERROR_SESSION_NOT_RUNNING;
    rt->loopThread=GetCurrentThreadId();
    std::unique_lock hold(rt->frameLock);
    if(!rt->begun.wait_for(hold,std::chrono::seconds(1),[]{return !rt->waited;})) rt->violate("xrWaitFrame twice");
    rt->waited=true;
    auto& row=rt->ahead;
    row={};
    row.waitIn=now();
    rt->readDrive();
    // The plan starts with the first pair of eyes, not with the title screen.
    if(rt->phaseStart && row.waitIn-rt->phaseStart>int64_t(rt->plan[rt->phase].seconds*1e9)){
        if(rt->phase+1<rt->plan.size()){++rt->phase;rt->phaseStart=row.waitIn;rt->origin=0;}
        else rt->close();
    }
    const auto hz=rt->plan[rt->phase].hz;
    const int64_t period=hz>0?int64_t(1e9/hz):0;
    int64_t told=period;
    constexpr int64_t lead=3'000'000;
    if(period){
        if(!rt->origin){rt->origin=row.waitIn+period+lead;rt->slot=-1;rt->steam.reset();}
        const int64_t started=(row.waitIn-rt->origin+period+lead)/period; // newest slot already open
        if(rt->steam){
            auto in=row.waitIn;
            if(const auto last=rt->value.load();rt->fence && rt->fence->GetCompletedValue()<last){   // the GPU still has the frame before
                static const HANDLE done=CreateEventW(nullptr,FALSE,FALSE,nullptr);
                hold.unlock();
                if(SUCCEEDED(rt->fence->SetEventOnCompletion(last,done))) WaitForSingleObject(done,500);
                hold.lock();
                in=now();
            }
            const bool half=rt->steam.half();
            const auto turn=rt->steam.next(in-rt->origin+period+lead,period,rt->slot);
            rt->slot=turn.slot;
            told=turn.period;
            if(half!=rt->steam.half() && rt->table) fprintf(rt->table,"# %s rate from frame %u\n",half?"full":"half",rt->frames+1);
        }else rt->slot=std::max(rt->slot+1,started);
        const auto until=rt->origin+rt->slot*period-period-lead;
        hold.unlock();                       // nobody else gets in: `waited` stays until this frame begins
        sleepUntil(until);
        hold.lock();
        fs->predictedDisplayTime=rt->origin+rt->slot*period;
    }else{
        ++rt->slot;
        fs->predictedDisplayTime=std::max(row.waitIn+13'333'333,row.display+1);
    }
    if(const auto* s=rt->due(rt->repeats,row.waitIn)){
        rt->repeating=unsigned(s->amount);
        if(rt->table) fprintf(rt->table,"# display time repeated for %u frames from frame %u\n",rt->repeating,rt->frames);
    }
    if(rt->repeating && rt->toldDisplay){--rt->repeating;fs->predictedDisplayTime=rt->toldDisplay;}
    rt->toldDisplay=fs->predictedDisplayTime;
    if(const auto* s=rt->due(rt->hides,row.waitIn)){
        rt->hiddenUntil=row.waitIn+int64_t(s->amount*1e9);
        if(rt->table) fprintf(rt->table,"# hidden for %.1f s from frame %u\n",s->amount,rt->frames);
    }
    row.hidden=row.waitIn<rt->hiddenUntil;
    if(row.hidden) ++rt->hiddenWaits;
    else if(rt->hiddenWaits){
        if(rt->table) fprintf(rt->table,"# hidden ended at frame %u: %u waits, %u of them ended with a picture (the last one, shown again)\n",
                              rt->frames,rt->hiddenWaits,rt->hiddenLayers.load());
        rt->hiddenWaits=0;
    }
    fs->predictedDisplayPeriod=period?told:13'333'333;
    fs->shouldRender=row.hidden?XR_FALSE:XR_TRUE;
    row.waitOut=now();
    row.slot=rt->slot;
    row.period=period;
    row.phase=rt->phase;
    row.display=fs->predictedDisplayTime;
    return XR_SUCCESS;
}
API(beginFrame)(XrSession,const XrFrameBeginInfo*){
    std::lock_guard hold(rt->frameLock);
    if(!rt->waited) return XR_ERROR_CALL_ORDER_INVALID;
    const bool dropped=rt->frame;
    rt->frame=true;
    rt->waited=false;
    rt->row=rt->ahead;
    rt->begun.notify_all();
    return dropped?XR_FRAME_DISCARDED:XR_SUCCESS;
}
API(locateViews)(XrSession,const XrViewLocateInfo* info,XrViewState* state,uint32_t cap,uint32_t* n,XrView* v){
    *n=2;
    state->viewStateFlags=15;
    if(cap<2) return cap?XR_ERROR_SIZE_INSUFFICIENT:XR_SUCCESS;
    const auto h=head(info->displayTime,rt->plan[rt->phase].moving && rt->phaseStart);
    rt->ask(info->displayTime,h.orientation);
    if(static XrTime last{};rt->load>0 && std::exchange(last,info->displayTime)!=info->displayTime){
        static std::mt19937 rng(7);
        static std::normal_distribution<double> noise;
        sleepUntil(now()+int64_t((rt->load+rt->loadJitter*std::abs(noise(rng)))*1e6));
    }
    for(int i=0;i<2;++i){
        const auto side=turn(h.orientation,{i?.032f:-.032f,0,0});
        v[i].pose={h.orientation,{h.position.x+side.x,h.position.y+side.y,h.position.z+side.z}};
        v[i].fov=i?XrFovf{-.742f,.950f,.759f,-.933f}:XrFovf{-.959f,.735f,.769f,-.925f};
    }
    return XR_SUCCESS;
}
API(endFrame)(XrSession,const XrFrameEndInfo* info){
    rt->hang('s');
    if(rt->gone && !rt->leaving) return XR_ERROR_SESSION_LOST;
    Row r;
    {
        std::lock_guard hold(rt->frameLock);
        if(!rt->frame) return XR_ERROR_CALL_ORDER_INVALID;
        rt->frame=false;
        r=rt->row;
    }
    if(info->displayTime!=r.display && !between()) rt->violate("another display time");
    if(r.hidden && info->layerCount) ++rt->hiddenLayers;
    const Chain* eye[2]{};
    const Chain* panel{};
    for(uint32_t i=0;i<info->layerCount;++i){
        if(info->layers[i]->type==XR_TYPE_COMPOSITION_LAYER_PROJECTION){
            auto* p=reinterpret_cast<const XrCompositionLayerProjection*>(info->layers[i]);
            r.kind|=2;
            for(int e=0;e<2;++e){
                eye[e]=&chain(p->views[e].subImage.swapchain);
                // One frame that got only one eye done keeps its image for the next one and shows the pair before: allowed.
                if(eye[e]->held==UINT32_MAX || rt->loopThread!=rt->drawThread) rt->kept[e]=0;
                else if(++rt->kept[e]>2) rt->violate("an eye image is held for a third frame");
            }
            r.serial=eye[0]->serial;
            if(eye[1]->serial!=r.serial && !between()) rt->violate("the eyes are not one pair");
            const auto from=rt->source(p->views[0].pose.orientation);
            r.meant=from.display;
            r.asked=from.at;
            if(!from.at && !between()) rt->violate("a pose nobody asked for");   // OFXR's own pictures: "asked" is 0 in the table
        }else if(info->layers[i]->type==XR_TYPE_COMPOSITION_LAYER_QUAD){
            r.kind|=1;
            panel=&chain(reinterpret_cast<const XrCompositionLayerQuad*>(info->layers[i])->subImage.swapchain);
        }
    }
    if((r.kind&2) && !rt->phaseStart){
        rt->phaseStart=now();
        std::lock_guard hold(rt->padLock);
        rt->scriptStart=rt->phaseStart;
    }
    if(rt->drive) rt->drive->kind=uint32_t(r.kind);
    rt->stall();
    r.shot=rt->photograph(eye[0],eye[1],panel);
    r.reader=rt->tiles && (r.kind&2)?rt->sample(eye):-1;
    r.index=rt->frames++;
    r.value=++rt->value;
    if(rt->drive){
        std::array<HeadsetBurst::Eye,2> eyes{};
        for(int e=0;e<2;++e) if(eye[e]) eyes[e]={eye[e]->images[eye[e]->last].Get(),eye[e]->format};
        rt->burst.step(rt->device.Get(),rt->queue.Get(),rt->fence.Get(),eyes,{r.index,r.serial,uint32_t(r.kind),-1,r.display,r.meant,now()},r.value,(rt->driven.flags&4)!=0,rt->stem);
    }
    rt->queue->Signal(rt->fence.Get(),r.value);
    r.end=now();
    {
        std::lock_guard hold(rt->lock);
        rt->pending.push_back(r);
    }
    rt->wake.notify_one();
    return XR_SUCCESS;
}
API(getProc)(XrInstance,const char* name,PFN_xrVoidFunction* out){
    static const std::map<std::string,PFN_xrVoidFunction> table{
#define ENTRY(n,f) {n,reinterpret_cast<PFN_xrVoidFunction>(f)}
        ENTRY("xrGetInstanceProcAddr",getProc),ENTRY("xrCreateInstance",createInstance),ENTRY("xrDestroyInstance",destroyInstance),
        ENTRY("xrGetInstanceProperties",instanceProperties),ENTRY("xrEnumerateInstanceExtensionProperties",extensions),
        ENTRY("xrGetSystem",getSystem),ENTRY("xrGetD3D12GraphicsRequirementsKHR",requirements),
        // asked by a layer in between
        ENTRY("xrConvertTimeToWin32PerformanceCounterKHR",timeToCounter),ENTRY("xrEnumerateViewConfigurations",viewConfigurations),
        ENTRY("xrGetViewConfigurationProperties",viewConfiguration),ENTRY("xrEnumerateEnvironmentBlendModes",blendModes),
        ENTRY("xrGetSystemProperties",systemProperties),
        ENTRY("xrConvertWin32PerformanceCounterToTimeKHR",counterToTime),
        ENTRY("xrCreateSession",createSession),ENTRY("xrDestroySession",destroySession),ENTRY("xrPollEvent",pollEvent),
        ENTRY("xrBeginSession",beginSession),ENTRY("xrEndSession",endSession),
        ENTRY("xrCreateReferenceSpace",createReferenceSpace),ENTRY("xrCreateActionSpace",createActionSpace),
        ENTRY("xrDestroySpace",destroySpace),ENTRY("xrStringToPath",stringToPath),
        ENTRY("xrCreateActionSet",createActionSet),ENTRY("xrDestroyActionSet",destroyActionSet),ENTRY("xrCreateAction",createAction),
        ENTRY("xrSuggestInteractionProfileBindings",suggest),ENTRY("xrPathToString",pathToString),
        ENTRY("xrGetCurrentInteractionProfile",profile),ENTRY("xrAttachSessionActionSets",attach),
        ENTRY("xrSyncActions",syncActions),ENTRY("xrGetActionStatePose",statePose),ENTRY("xrGetActionStateFloat",stateFloat),
        ENTRY("xrGetActionStateBoolean",stateBoolean),ENTRY("xrGetActionStateVector2f",stateVector),
        ENTRY("xrApplyHapticFeedback",haptic),ENTRY("xrStopHapticFeedback",stopHaptic),ENTRY("xrLocateSpace",locateSpace),
        ENTRY("xrEnumerateViewConfigurationViews",viewSizes),ENTRY("xrEnumerateSwapchainFormats",formats),
        ENTRY("xrCreateSwapchain",createSwapchain),ENTRY("xrDestroySwapchain",destroySwapchain),
        ENTRY("xrEnumerateSwapchainImages",swapchainImages),ENTRY("xrAcquireSwapchainImage",acquire),
        ENTRY("xrWaitSwapchainImage",waitImage),ENTRY("xrReleaseSwapchainImage",release),
        ENTRY("xrWaitFrame",waitFrame),ENTRY("xrBeginFrame",beginFrame),ENTRY("xrLocateViews",locateViews),ENTRY("xrEndFrame",endFrame)
#undef ENTRY
    };
    const auto found=table.find(name);
    *out=found==table.end()?nullptr:found->second;
    return *out?XR_SUCCESS:XR_ERROR_FUNCTION_UNSUPPORTED;
}
}

extern "C" __declspec(dllexport) XrResult XRAPI_CALL xrNegotiateLoaderRuntimeInterface(const XrNegotiateLoaderInfo* loader,
                                                                                       XrNegotiateRuntimeRequest* request){
    if(!loader || !request || loader->structType!=XR_LOADER_INTERFACE_STRUCT_LOADER_INFO ||
       request->structType!=XR_LOADER_INTERFACE_STRUCT_RUNTIME_REQUEST ||
       loader->minInterfaceVersion>XR_CURRENT_LOADER_RUNTIME_VERSION) return XR_ERROR_INITIALIZATION_FAILED;
    request->runtimeInterfaceVersion=XR_CURRENT_LOADER_RUNTIME_VERSION;
    request->runtimeApiVersion=XR_MAKE_VERSION(1,0,0);
    request->getInstanceProcAddr=getProc;
    return XR_SUCCESS;
}
