// The seat lever end to end without a headset: a scripted OpenXR runtime, the
// real Display, Seat and Cockpit, WARP copies. The camera hook is mirrored in
// frame(): Limits::home=Tracking::home before Seat::locate.
//
//   seat_runtime_test <cockpit.ac6mesh> <scratch dir>
#include "lean_hand.hpp"
#include "xr.hpp"
#include "log.h"
#include <dxgi1_4.h>
#include <iostream>
#include <algorithm>
#include <map>
#include <atomic>
#include <string>

namespace {
ID3D12Device* device;
Microsoft::WRL::ComPtr<ID3D12Resource> images[3];
unsigned allocated;
uint32_t eyeSide=128;    // pixels; hud_glass.cpp looks at larger ones
XrSessionState eventState=XR_SESSION_STATE_READY;
XrTime predicted=0,period=11'111'111;
bool inFrame=false,forceGrip=true;
XrAction poseAction{},fingersAction{},forceAction{},pressureAction{},hapticAction{},rightStick{},secondaryAction{},clickAction{},primaryAction{},padAction{};
int ticks[2]{}; // light, firm
XrDuration lastPulse[2]{}; // of each hand
bool controllerNews{}; // the next event names the controllers again
struct { bool on,deaf;float level[2],tone[2];int stops; } felt; // the rumble of the game, in both hands
XrVector2f rightSample{};
std::atomic<bool> recenterPulse{};
int taken=0,others=0;    // the faint one of the seat lever; those of the other controls
struct {ac6::Vec position{};float yaw{};} head;
bool headLost{}; // the runtime does not know where the headset is
struct {
    ac6::Vec position{};float pressure{};bool tracked=true;
    XrVector2f stick{};float trigger{};bool primary{},secondary{},click{};
    ac6::Rot over{0,0,0,1};                   // leant and turned, on top of the way the pilot faces
} hand[2];
const ac6::Rot asideRight{0,0,-.19866933f,.98006658f},notAside{0,0,0,1};       // most of the way of a stick to the right, for a pilot who faces ahead
// A controller by its real controls. A test names the profile the runtime reports and
// sets values by OpenXR path; the program's own bindings decide what they do. Without
// a profile, `hand` above feeds the actions directly.
struct {
    std::string profile;
    std::vector<std::string> refused; // controls this runtime does not know
    std::map<std::string,std::vector<std::pair<XrAction,std::string>>> bound;
    std::map<std::string,XrVector2f> raw;
    bool asleep{};                            // switched off: no action is active
} rig;
std::vector<std::string> paths; // XrPath 100 and up
std::string textOf(XrPath p){return p==10?"/user/hand/left":p==11?"/user/hand/right":p>=100?paths[size_t(p-100)]:"";}
// What the action reads now. An unbound one is inactive.
bool rigged(const XrActionStateGetInfo* get,XrVector2f& value,XrBool32& active){
    value={};active=false;
    if(rig.asleep) return false;
    for(const auto& [action,path]:rig.bound[rig.profile]){
        if(action!=get->action || path.rfind(textOf(get->subactionPath),0)!=0) continue;
        active=true;
        if(auto it=rig.raw.find(path);it!=rig.raw.end()) value=it->second;
    }
    return active;
}
#define CHECK(x) do{if(!(x)){std::cerr<<"seat_runtime line "<<__LINE__<<" "<<#x<<"\n";std::exit(2);}}while(false)
// The software renderer may need seconds for a picture on a busy PC, and the blitter gives up
// after one. Take every picture before the next one begins, as a compositor would.
ID3D12CommandQueue* drawing;
void picture(){
    static Microsoft::WRL::ComPtr<ID3D12Fence> done;
    static UINT64 count;
    static ULONGLONG longest=500;
    const auto start=GetTickCount64();
    CHECK(done || SUCCEEDED(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&done))));
    CHECK(SUCCEEDED(drawing->Signal(done.Get(),++count)));
    while(done->GetCompletedValue()<count && GetTickCount64()-start<60000) Sleep(1);
    CHECK(done->GetCompletedValue()==count);
    const auto ms=GetTickCount64()-start;
    if(ms>longest) std::cerr<<"picture "<<count<<" took "<<(longest=ms)<<" ms\n";
}
XrResult XRAPI_CALL requirements(XrInstance,XrSystemId,XrGraphicsRequirementsD3D12KHR* p){
    p->adapterLuid=device->GetAdapterLuid();
    p->minFeatureLevel=D3D_FEATURE_LEVEL_11_0;
    return XR_SUCCESS;
}
template<class T> T id(uintptr_t n){return reinterpret_cast<T>(n);}
}
extern "C" {
#define API(name) XrResult XRAPI_CALL name
API(xrCreateInstance)(const XrInstanceCreateInfo*,XrInstance* p){*p=id<XrInstance>(1);return XR_SUCCESS;}
API(xrGetInstanceProcAddr)(XrInstance,const char*,PFN_xrVoidFunction* p){
    *p=reinterpret_cast<PFN_xrVoidFunction>(requirements);return XR_SUCCESS;
}
API(xrGetSystem)(XrInstance,const XrSystemGetInfo*,XrSystemId* p){*p=1;return XR_SUCCESS;}
API(xrCreateSession)(XrInstance,const XrSessionCreateInfo* info,XrSession* p){
    drawing=static_cast<const XrGraphicsBindingD3D12KHR*>(info->next)->queue;
    *p=id<XrSession>(1);return XR_SUCCESS;
}
API(xrCreateReferenceSpace)(XrSession,const XrReferenceSpaceCreateInfo*,XrSpace* p){*p=id<XrSpace>(1);return XR_SUCCESS;}
API(xrCreateActionSet)(XrInstance,const XrActionSetCreateInfo*,XrActionSet* p){*p=id<XrActionSet>(1);return XR_SUCCESS;}
API(xrCreateAction)(XrActionSet,const XrActionCreateInfo* info,XrAction* a){
    static uintptr_t next=0;
    *a=id<XrAction>(++next);
    if(!strcmp(info->actionName,"pressure_force")) forceAction=*a;
    else if(!strcmp(info->actionName,"pressure")) pressureAction=*a;
    else if(!strcmp(info->actionName,"haptic")) hapticAction=*a;
    else if(!strcmp(info->actionName,"fingers")) fingersAction=*a;
    else if(!strcmp(info->actionName,"right_stick")) rightStick=*a;
    else if(!strcmp(info->actionName,"primary")) primaryAction=*a;
    else if(!strcmp(info->actionName,"secondary")) secondaryAction=*a;
    else if(!strcmp(info->actionName,"click")) clickAction=*a;
    else if(!strcmp(info->actionName,"pad")) padAction=*a;
    CHECK((info->actionType==XR_ACTION_TYPE_VIBRATION_OUTPUT)==!strcmp(info->actionName,"haptic"));
    return XR_SUCCESS;
}
API(xrStringToPath)(XrInstance,const char* s,XrPath* p){
    if(!strcmp(s,"/user/hand/left")) *p=10;
    else if(!strcmp(s,"/user/hand/right")) *p=11;
    else{
        const auto it=std::find(paths.begin(),paths.end(),s);
        *p=XrPath(100+(it-paths.begin()));
        if(it==paths.end()) paths.push_back(s);
    }
    return XR_SUCCESS;
}
API(xrPathToString)(XrInstance,XrPath p,uint32_t room,uint32_t* n,char* out){
    const auto s=textOf(p);
    *n=uint32_t(s.size()+1);
    if(room<*n) return XR_ERROR_SIZE_INSUFFICIENT;
    memcpy(out,s.c_str(),*n);
    return XR_SUCCESS;
}
API(xrGetCurrentInteractionProfile)(XrSession,XrPath,XrInteractionProfileState* p){
    p->interactionProfile=XR_NULL_PATH;
    return rig.profile.empty()?XR_SUCCESS:xrStringToPath({},rig.profile.c_str(),&p->interactionProfile);
}
API(xrCreateActionSpace)(XrSession,const XrActionSpaceCreateInfo* info,XrSpace* p){*p=id<XrSpace>(info->subactionPath);return XR_SUCCESS;}
API(xrGetActionStatePose)(XrSession,const XrActionStateGetInfo*,XrActionStatePose* p){p->isActive=true;return XR_SUCCESS;}
API(xrGetActionStateFloat)(XrSession,const XrActionStateGetInfo* get,XrActionStateFloat* p){
    if(!rig.profile.empty()){
        XrVector2f v;
        rigged(get,v,p->isActive);p->currentState=v.x;
        return XR_SUCCESS;
    }
    const auto& h=hand[get->subactionPath==11];
    const bool grip=get->action==forceAction || get->action==pressureAction;
    p->isActive=get->action!=fingersAction && (get->action!=forceAction || forceGrip);
    p->currentState=grip?h.pressure:h.trigger;
    return XR_SUCCESS;
}
API(xrApplyHapticFeedback)(XrSession,const XrHapticActionInfo* to,const XrHapticBaseHeader* v){
    const auto& h=*reinterpret_cast<const XrHapticVibration*>(v);
    lastPulse[to->subactionPath==11]=h.duration;
    if(h.duration==150'000'000){
        CHECK(to->subactionPath==11 && to->action==hapticAction && h.type==XR_TYPE_HAPTIC_VIBRATION);
        CHECK(std::abs(h.amplitude-.32f)<.001f && (h.frequency==170 || h.frequency==XR_FREQUENCY_UNSPECIFIED));
        CHECK(rightSample.x>.7f && rightSample.x>std::abs(rightSample.y));
        recenterPulse=true;
        if(!felt.on) return XR_SUCCESS;
    }
    if(felt.on){const int i=to->subactionPath==11;felt.level[i]=h.amplitude;felt.tone[i]=h.frequency;return XR_SUCCESS;}
    CHECK(to->action==hapticAction && h.type==XR_TYPE_HAPTIC_VIBRATION && h.duration>0 && h.duration<=100'000'000 &&
          h.amplitude>0 && h.amplitude<=1);
    // The faint ones (switch_feel.hpp), in either hand. main() counts them: there only the right hand takes the lever, and works
    // nothing else. The tests that include this file work COM, the volume and the rockers.
    using Feel=ac6::SwitchFeel;
    for(const auto t:{Feel::push,Feel::notch,Feel::start}) if(h.amplitude==t.strength){
        CHECK((to->subactionPath==10 || to->subactionPath==11) && h.duration==t.ms*1'000'000LL);
        ++(to->subactionPath==11 && t.strength==Feel::push.strength?taken:others);
        return XR_SUCCESS;
    }
    CHECK(to->subactionPath==10); // only the left hand visits the ring
    ++ticks[h.amplitude>.5f];
    return XR_SUCCESS;
}
API(xrStopHapticFeedback)(XrSession,const XrHapticActionInfo* to){
    CHECK(to->action==hapticAction);
    if(to->subactionPath==11) recenterPulse=false;
    felt.level[to->subactionPath==11]=0;++felt.stops;
    return XR_SUCCESS;
}
API(xrGetActionStateBoolean)(XrSession,const XrActionStateGetInfo* get,XrActionStateBoolean* p){
    if(!rig.profile.empty()){
        XrVector2f v;
        rigged(get,v,p->isActive);p->currentState=v.x>.5f;
        return XR_SUCCESS;
    }
    const auto& h=hand[get->subactionPath==11];
    p->isActive=true;
    p->currentState=get->action==primaryAction?h.primary:get->action==secondaryAction?h.secondary:
                    get->action==clickAction && h.click;
    return XR_SUCCESS;
}
API(xrGetActionStateVector2f)(XrSession,const XrActionStateGetInfo* get,XrActionStateVector2f* p){
    if(!rig.profile.empty()) rigged(get,p->currentState,p->isActive);
    else {
        p->isActive=get->action!=padAction;
        p->currentState=p->isActive?hand[get->action==rightStick].stick:XrVector2f{};
    }
    if(get->action==rightStick) rightSample=p->isActive?p->currentState:XrVector2f{};
    return XR_SUCCESS;
}
API(xrLocateSpace)(XrSpace which,XrSpace,XrTime time,XrSpaceLocation* p){
    CHECK(time==predicted);
    const auto& h=hand[which==id<XrSpace>(11)];
    p->locationFlags=h.tracked?15:3;
    p->pose.orientation=ac6::Handle::times(h.over,{0,std::sin(head.yaw/2),0,std::cos(head.yaw/2)});
    p->pose.position=h.position;
    return XR_SUCCESS;
}
API(xrSuggestInteractionProfileBindings)(XrInstance,const XrInteractionProfileSuggestedBinding* info){
    std::vector<std::pair<XrAction,std::string>> all;
    for(uint32_t i=0;i<info->countSuggestedBindings;++i){
        const auto& b=info->suggestedBindings[i];
        all.push_back({b.action,textOf(b.binding)});
        CHECK(b.action && all.back().second.size()>16);
        for(const auto& no:rig.refused) if(all.back().second.ends_with(no)) return XR_ERROR_PATH_UNSUPPORTED;
    }
    rig.bound[textOf(info->interactionProfile)]=std::move(all); // the last accepted set counts
    return XR_SUCCESS;
}
API(xrAttachSessionActionSets)(XrSession,const XrSessionActionSetsAttachInfo*){return XR_SUCCESS;}
API(xrSyncActions)(XrSession,const XrActionsSyncInfo*){return felt.deaf?XR_SESSION_NOT_FOCUSED:XR_SUCCESS;}
API(xrDestroyActionSet)(XrActionSet){return XR_SUCCESS;}
API(xrEnumerateSwapchainFormats)(XrSession,uint32_t cap,uint32_t* n,int64_t* f){*n=1;if(cap)*f=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;return XR_SUCCESS;}
API(xrEnumerateViewConfigurationViews)(XrInstance,XrSystemId,XrViewConfigurationType,uint32_t,uint32_t* n,XrViewConfigurationView* v){
    *n=2;
    for(int i=0;i<2;++i) v[i].recommendedImageRectWidth=v[i].recommendedImageRectHeight=eyeSide;
    return XR_SUCCESS;
}
API(xrCreateSwapchain)(XrSession,const XrSwapchainCreateInfo* info,XrSwapchain* p){
    CHECK(allocated<3);
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC d{};
    d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width=info->width;d.Height=info->height;
    d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;
    d.Format=DXGI_FORMAT(info->format);
    d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    CHECK(SUCCEEDED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&images[allocated]))));
    *p=id<XrSwapchain>(++allocated);
    return XR_SUCCESS;
}
API(xrEnumerateSwapchainImages)(XrSwapchain h,uint32_t cap,uint32_t* n,XrSwapchainImageBaseHeader* p){
    *n=1;
    if(cap) reinterpret_cast<XrSwapchainImageD3D12KHR*>(p)->texture=images[reinterpret_cast<uintptr_t>(h)-1].Get();
    return XR_SUCCESS;
}
API(xrPollEvent)(XrInstance,XrEventDataBuffer* p){
    if(controllerNews){
        XrEventDataInteractionProfileChanged e{XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED};
        e.session=id<XrSession>(1);
        memcpy(p,&e,sizeof(e));
        controllerNews=false;
        return XR_SUCCESS;
    }
    if(!eventState) return XR_EVENT_UNAVAILABLE;
    XrEventDataSessionStateChanged e{XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED};
    e.session=id<XrSession>(1);
    e.state=eventState;
    memcpy(p,&e,sizeof(e));
    eventState=XR_SESSION_STATE_UNKNOWN;
    return XR_SUCCESS;
}
API(xrBeginSession)(XrSession,const XrSessionBeginInfo*){return XR_SUCCESS;}
API(xrEndSession)(XrSession){return XR_SUCCESS;}
API(xrWaitFrame)(XrSession,const XrFrameWaitInfo*,XrFrameState* fs){
    fs->predictedDisplayPeriod=11'111'111;
    fs->predictedDisplayTime=predicted+=period;
    fs->shouldRender=true;
    return XR_SUCCESS;
}
API(xrBeginFrame)(XrSession,const XrFrameBeginInfo*){CHECK(!inFrame);inFrame=true;return XR_SUCCESS;}
API(xrLocateViews)(XrSession,const XrViewLocateInfo*,XrViewState* state,uint32_t,uint32_t* n,XrView* v){
    *n=2;state->viewStateFlags=headLost?0:15;
    for(int i=0;i<2;++i){
        const XrQuaternionf q{0,std::sin(head.yaw/2),0,std::cos(head.yaw/2)};
        v[i].pose={q,ac6::plus(head.position,ac6::rotate(q,{i?.032f:-.032f,0,0}))};
        v[i].fov={-.9f,.9f,.9f,-.9f};
    }
    return XR_SUCCESS;
}
API(xrAcquireSwapchainImage)(XrSwapchain,const XrSwapchainImageAcquireInfo*,uint32_t* p){*p=0;return XR_SUCCESS;}
API(xrWaitSwapchainImage)(XrSwapchain,const XrSwapchainImageWaitInfo*){return XR_SUCCESS;}
API(xrReleaseSwapchainImage)(XrSwapchain,const XrSwapchainImageReleaseInfo*){return XR_SUCCESS;}
API(xrEndFrame)(XrSession,const XrFrameEndInfo* end){CHECK(inFrame && end->displayTime==predicted);inFrame=false;picture();return XR_SUCCESS;}
API(xrDestroySwapchain)(XrSwapchain){return XR_SUCCESS;}
API(xrDestroySpace)(XrSpace){return XR_SUCCESS;}
API(xrDestroySession)(XrSession){return XR_SUCCESS;}
API(xrDestroyInstance)(XrInstance){return XR_SUCCESS;}
}

namespace {
using namespace ac6;
bool same(Vec a,Vec b,float e){const Vec d=minus(a,b);return dot(d,d)<e*e;}
struct Run {
    Display& xr;
    const ervr::Dx12Frame& f;
    Seat seat{};
    std::optional<Pair> pair{};
    XrPosef panel{{0,0,0,1},{0,0,-2}};
    bool reset{};
    Vec eye{};          // head in cabin metres, from the stock eye point
    float step{};       // largest change of the head between two frames
    unsigned frames{};
    // Hands are given in stock seat metres of the recentred origin.
    void reach(int i,Vec p,float pressure){
        const Vec d=Camera{}.fromXR(minus(p,eyePoint));
        hand[i].position=plus(panel.position,rotate(panel.orientation,plus(d,{0,0,2})));
        hand[i].pressure=pressure;
        hand[i].over=notAside;
    }
    // Upright as it took hold, or leant the way it went on its stick: `by`, metres.
    void lean(int i,Vec by,bool twist=false){const Rot o=panel.orientation;hand[i].over=Handle::times(o,Handle::times(leansWith(by,twist),inverse(o)));}
    // The hand of somebody who reaches for this place of the cabin, as it is seen from the seat: that one may have been moved.
    void at(int i,Vec p,float pressure){reach(i,minus(p,xr.seat().position),pressure);}
    void frame(){
        auto t=xr.start(1);
        CHECK(t);
        reset=t->recenter;
        if(t->recenter) seat.recenter();
        Limits limits;
        limits.home=t->home;
        pair=seat.locate(t->time,{},t->eyes,1,limits);
        CHECK(pair && xr.copy(f,*pair,0) && xr.copy(f,*pair,1) && xr.finish(&*pair));
        panel=pair->panel;
        const Vec now=scale(plus(pair->eye[0].cabin.position,pair->eye[1].cabin.position),.5f);
        const Vec d=minus(now,eye);
        if(frames++) step=std::max(step,std::sqrt(dot(d,d)));
        eye=now;
    }
};

// The ejection ring goes with the seat, and the seat stands under the eyes of a pilot of this size. As the hand counts, from the eyes.
Vec ringAt(const Display& xr){
    const Vec home=xr.seat().position;
    return plus(EjectHandle::grip,minus(Pilot::seated(home,bodysize::scale()).seat,home));
}

bool run(const std::wstring& mesh,const std::filesystem::path& dir){
    using Microsoft::WRL::ComPtr;
    ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter> warp;ComPtr<ID3D12Device> dev;ComPtr<ID3D12CommandQueue> queue;
    CHECK(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) &&
          SUCCEEDED(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev))));
    D3D12_COMMAND_QUEUE_DESC q{};
    CHECK(SUCCEEDED(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue))));
    device=dev.Get();
    ComPtr<ID3D12Resource> back;
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC d{};
    d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=d.Height=256;
    d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    CHECK(SUCCEEDED(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_PRESENT,nullptr,IID_PPV_ARGS(&back))));
    const ervr::Dx12Frame f{dev.Get(),queue.Get(),back.Get(),256,256,DXGI_FORMAT_R8G8B8A8_UNORM};
    std::filesystem::create_directories(dir);
    const auto file=dir/L"AC6VR.seat.ini";
    ervr::LogInit((dir/L"seat.log").wstring(),ervr::LogLevel::Info);
    std::filesystem::remove(file);
    const Vec grab=plus(SeatHome::nearest({.28f,.36f,.08f}),{0,.02f,0});
    Vec saved=SeatTravel::rest;
    for(int start=0;start<3;++start){
        // Three starts of the program. The first finds a damaged file and has
        // to begin at the stock position.
        if(!start) std::ofstream(file)<<"[SeatHome]\nHeight=oops\n";
        forceGrip=start!=1; // Index force, then squeeze travel (or hand tracking)
        const float hold=forceGrip?.5f:.9f;
        for(auto& i:images) i.Reset();
        allocated=0;inFrame=false;
        eventState=XR_SESSION_STATE_READY;
        head={{.2f,1.1f,-.3f},.4f*start};
        hand[0]=hand[1]={};
        Display xr;
        CHECK(xr.open(f,false,mesh));
        xr.simulatedSeat(file);
        CHECK(same(xr.seat().position,saved,1.5e-4f));
        Run r{xr,f};
        if(start==2){
            // Sorties with the power off, and no controller that has been on since the game began, or one that was seen and is gone
            // again: it stays dark, ten seconds each (BACKLOG 161). One press of A on the gamepad then, and the hands do it.
            for(auto& h:hand) h.tracked=false;
            period=50'000'000;
            r.frame();
            xr.simulatedIgnition(true);
            CHECK(xr.cabin().starting());
            const auto sortie=[&]{
                xr.follow(scene::Step{.sortie=true,.play=true});
                for(int k=0;k<200;++k){
                    xr.follow({.play=true});r.frame();
                    CHECK(xr.cabin().starting() && !xr.cabin().ignition.powered && std::ranges::all_of(xr.cabin().ignition.travel,[](float v){return v==0;}));
                }
                xr.simulatedPad.wButtons=XINPUT_GAMEPAD_A;
                r.frame();
                xr.simulatedPad={};
                int k=1;
                for(;k<130 && !xr.cabin().ignition.powered;++k){xr.follow({.play=true});r.frame();}
                CHECK(xr.cabin().ignition.powered);
                return k*.05f;
            };
            const int counted[2]{taken,others};
            const float alone=sortie();
            hand[0].tracked=true;r.frame();hand[0].tracked=false;
            const float seen=sortie();
            std::cout<<"no controller: dark for as long as nobody presses, "<<alone<<" s after a press the starter is in, once one was seen "<<seen<<" s\n";
            CHECK(alone<5 && seen<5);
            for(int k=0;k<20 && xr.handsFollow();++k) r.frame();   // one second: they go home
            CHECK(!xr.handsFollow());
            xr.simulatedIgnition(false);
            CHECK(!xr.cabin().starting());
            taken=counted[0];others=counted[1];     // the switches of the start ticked as well: at the end it is the lever that is counted
            period=11'111'111;
            for(auto& h:hand) h.tracked=true;
            xr.simulatedKeys[1]=true;           // the recentre that the first frame of a start has
        }
        r.reach(0,{-.2f,.6f,0},0);r.reach(1,{.2f,.6f,0},0);
        r.frame();
        xr.simulatedKeys[1]=false;
        CHECK(r.reset && same(r.eye,saved,1.5e-4f)); // starts at the saved home
        std::cout<<"start "<<start<<": home "<<r.eye.y*1000<<" mm up, "<<r.eye.z*1000<<" mm forward\n";
        const Vec from=xr.seat().position;
        // Hands are where the user sees the lever: raw = cabin - shift.
        const Vec raw=minus(grab,from);
        r.reach(1,raw,0);r.frame();r.reach(1,raw,0);r.frame();
        CHECK(xr.seat().hover && xr.seat().owner<0);
        r.reach(1,raw,hold);r.frame();
        CHECK(xr.seat().owner==1 && same(r.eye,from,1e-5f));
        r.step=0;
        // Hand down 45 mm and back 25 mm, 30 mm sideways: head up and forward.
        const Vec pull{.030f,start==1?.020f:-.045f,start==1?.015f:-.025f};
        for(int k=1;k<=20;++k){
            r.reach(1,plus(raw,scale(pull,k/20.f)),hold);
            r.frame();
            CHECK(xr.seat().owner==1 && same(r.eye,SeatTravel::clamp(plus(from,{0,-pull.y*k/20,-pull.z*k/20})),1e-5f));
            CHECK(r.eye.x<1e-5f && r.eye.x>-1e-5f && same(r.pair->home,r.eye,1e-5f));
        }
        CHECK(r.step<.0027f);
        const Vec at=r.eye;
        auto disk=SeatHomeFile{file}.load();
        CHECK(start?disk && same(*disk,from,1e-4f):!disk); // not while holding
        // Release: nothing jumps, and the file is written once, now.
        r.step=0;
        r.reach(1,plus(raw,pull),0);r.frame();
        CHECK(xr.seat().owner<0 && same(r.eye,at,1e-6f) && std::filesystem::exists(file));
        disk=SeatHomeFile{file}.load();
        CHECK(disk && same(*disk,at,1e-4f));
        for(int k=0;k<8;++k){r.reach(1,plus(raw,scale(pull,1+k*.4f)),0);r.frame();}
        CHECK(r.step<1e-6f);
        // Lean and turn, then recentre with F1: back to the home position,
        // with the new heading and the new sideways centre.
        head={{.29f,1.17f,-.36f},head.yaw+.3f};
        r.frame();
        CHECK(!same(r.eye,at,.03f));
        xr.simulatedKeys[1]=true;r.frame();xr.simulatedKeys[1]=false;
        CHECK(r.reset && same(r.eye,at,1e-6f));
        CHECK(r.pair->eye[0].cabin.forward.z>.99999f);
        CHECK(!r.reset || same(xr.seat().position,at,1e-6f));
        // The lever by itself: taken and let go at once, and the view is centred as with F1, once the pilot has looked up.
        // Once is enough: at the second start, with a home position that was saved.
        if(start==1){
            const Vec rest=minus(grab,at);
            head={{.17f,1.11f,-.27f},head.yaw-.8f};
            r.frame();
            CHECK(!same(r.eye,at,.03f));
            r.reach(1,rest,0);r.frame();r.frame();
            r.reach(1,rest,hold);r.frame();
            CHECK(xr.seat().owner==1);
            for(int k=1;k<=6;++k){r.reach(1,plus(rest,{0,-.001f*k,0}),hold);r.frame();CHECK(!r.reset);}
            r.reach(1,rest,0);r.frame();
            CHECK(!r.reset && xr.seat().owner<0 && same(xr.seat().position,at,1e-6f));
            const float turned=head.yaw+.5f;                    // the head comes round from the lever
            for(int k=0;k<30;++k){head.yaw+=.5f/30;r.frame();CHECK(!r.reset);}
            int waited=0;
            for(;waited<60 && !r.reset;++waited) r.frame();
            CHECK(waited>15 && waited<30 && std::abs(head.yaw-turned)<1e-4f);
            CHECK(same(r.eye,at,1e-6f) && r.pair->eye[0].cabin.forward.z>.99999f && same(xr.seat().position,at,1e-6f));
            for(int k=0;k<40;++k){r.frame();CHECK(!r.reset);}
        }
        // Ends: 30 cm pulls. The seat stops, the picture never steps, and the
        // return of the hand picks the seat up again where it left the lever.
        // Once with force and once with squeeze travel.
        for(Vec dir:{Vec{0,-1,0},Vec{0,1,0},Vec{0,0,-1},Vec{0,0,1}}){
            if(start==2) break;
            const Vec here=xr.seat().position,rest=minus(grab,here);
            r.reach(1,rest,0);r.frame();
            r.reach(1,rest,hold);r.frame();
            CHECK(xr.seat().owner==1);
            r.step=0;
            for(int k=1;k<=15;++k){r.reach(1,plus(rest,scale(dir,.02f*k)),hold);r.frame();}
            const Vec end=SeatTravel::clamp(minus(here,scale(dir,.3f)));
            CHECK(same(r.eye,end,1e-5f) && r.step<.0245f);
            for(int k=14;k>=0;--k){r.reach(1,plus(rest,scale(dir,.02f*k)),hold);r.frame();}
            CHECK(same(r.eye,here,1e-5f) && r.step<.0245f);
            r.reach(1,rest,0);r.frame();
            if(!start) std::cout<<"  end stop "<<end.y*1000<<" mm up, "<<end.z*1000<<" mm forward\n";
        }
        if(start==1){
            // The ejection ring where the moved seat carries it. F11 first.
            const Vec at=ringAt(xr);
            CHECK(!same(xr.seat().position,{},.03f));
            r.reach(0,at,0);r.frame();
            xr.simulatedKeys[4]=true;r.frame();xr.simulatedKeys[4]=false;
            r.frame();
            for(int pull=0;pull<2;++pull){
                r.reach(0,at,0);r.frame();r.frame();
                r.reach(0,at,hold);r.frame();
                for(int k=1;k<=12;++k){r.reach(0,plus(at,{0,.005f*k,0}),hold);r.frame();}
                r.frame();
            }
            // One light tick on arrival, a firm one for each of the grabs.
            CHECK(ticks[0]==1 && ticks[1]==2);
            r.reach(0,{-.2f,.6f,0},0);r.frame();
            // The game's own rumble in both hands (haptics.hpp). They hold nothing, and the last tick of a ring is over.
            r.reach(1,{.2f,.6f,0},0);
            Sleep(70);r.frame();
            const auto game=[](uint16_t heavy,uint16_t light){haptics::wish.ask(heavy,light,haptics::clock());};
            const auto both=[](float v){return std::abs(felt.level[0]-v)<.005f && std::abs(felt.level[1]-v)<.005f;};
            felt.on=true;felt.stops=0;
            r.frame();CHECK(both(0) && !felt.stops);
            game(0x8000,0);r.frame();CHECK(both(.5f) && felt.tone[0]==XR_FREQUENCY_UNSPECIFIED);
            game(0,0);r.frame();CHECK(both(0) && felt.stops==2);
            game(0,0x7fff);r.frame();CHECK(both(.5f) && felt.tone[1]==320);
            // Each of these ends it, whatever the game still asks; and what it asks afterwards is felt again.
            const auto on=[&]{game(0xffff,0);r.frame();return both(1);};
            CHECK(on());xr.hush(true);CHECK(both(0));game(0xffff,0);r.frame();CHECK(both(0));xr.hush(false);
            CHECK(on());xr.simulatedFront=false;game(0xffff,0);r.frame();CHECK(both(0));xr.simulatedFront=true;
            CHECK(on());xr.menus(true);CHECK(both(0));CHECK(on());xr.menus(false);CHECK(both(0));
            CHECK(on());const int stops=felt.stops;
            eventState=XR_SESSION_STATE_VISIBLE;felt.deaf=true;game(0xffff,0);r.frame();CHECK(both(0) && felt.stops==stops+2);
            game(0xffff,0);r.frame();CHECK(both(0));
            eventState=XR_SESSION_STATE_FOCUSED;felt.deaf=false;r.frame();
            CHECK(on());felt.deaf=true;game(0xffff,0);r.frame();CHECK(both(0));felt.deaf=false;   // before the event comes
            CHECK(on());Sleep(200);r.frame();CHECK(both(0));     // the game hangs
            felt.on=false;
            r.frame();r.frame();
        }
        // Recentre while holding: the grip is dropped, the position is kept.
        const Vec here=xr.seat().position,rest=minus(grab,here);
        r.reach(1,rest,0);r.frame();r.reach(1,rest,hold);r.frame();
        r.reach(1,plus(rest,{0,-.01f,0}),hold);r.frame();
        const Vec mid=r.eye;
        xr.simulatedKeys[1]=true;r.frame();xr.simulatedKeys[1]=false;
        CHECK(xr.seat().owner<0 && same(r.eye,mid,1e-6f));
        r.reach(1,plus(rest,{0,-.05f,0}),hold);r.frame();
        CHECK(xr.seat().owner<0 && same(r.eye,mid,1e-6f));
        // Lost tracking of the hand does the same.
        r.reach(1,minus(grab,mid),0);r.frame();r.reach(1,minus(grab,mid),hold);r.frame();
        CHECK(xr.seat().owner==1);
        hand[1].tracked=false;r.frame();hand[1].tracked=true;
        CHECK(xr.seat().owner<0 && same(r.eye,mid,1e-6f));
        // Quit while holding: the last position is still saved.
        r.reach(1,minus(grab,mid),0);r.frame();r.reach(1,minus(grab,mid),hold);r.frame();
        r.reach(1,plus(minus(grab,mid),{0,.004f,0}),hold);r.frame();
        CHECK(xr.seat().owner==1);
        saved=xr.seat().position;
        CHECK(same(saved,SeatTravel::clamp(plus(mid,{0,-.004f,0})),1e-5f));
        // And with the motors on, which the hand on the lever feels as well as the empty one.
        Sleep(70);r.frame();
        felt.on=true;
        haptics::wish.ask(0xffff,0,haptics::clock());r.frame();
        CHECK(felt.level[0]==1 && felt.level[1]==1);
        felt.on=false;
    }
    CHECK(!felt.level[0] && !felt.level[1]);
    // The grip that ended with the program was saved as well.
    auto last=SeatHomeFile{file}.load();
    CHECK(last && same(*last,saved,1e-4f));
    std::error_code e;
    std::filesystem::remove(file,e);
    // The lines a headset run is judged by.
    ervr::LogShutdown();
    std::ifstream in(dir/L"seat.log");
    const std::string log{std::istreambuf_iterator<char>(in),{}};
    auto count=[&](const char* text){
        int n=0;
        for(size_t at=0;(at=log.find(text,at))!=std::string::npos;++at) ++n;
        return n;
    };
    const int grabs=count("Seat lever hand=1"),drops=count("Seat lever hand=-1"),saves=count("Seat home saved"),
              pulls=count("Ejection ring pulled hand=0");
    std::cout<<"log: "<<grabs<<" grabs, "<<drops<<" releases, "<<saves<<" saves, "<<pulls<<" ring pulls\n";
    std::cout<<"taken: "<<taken<<" faint ticks\n";
    CHECK(ticks[0]==1 && ticks[1]==2 && taken==grabs && !others);
    CHECK(grabs>=12 && drops>=grabs-3 && saves>=3 && saves<=grabs && pulls==2);
    std::cout<<"PASS seat runtime: grab, move, release, recentre, four ends, lost hand, ring, log, three starts\n";
    return true;
}
}
int wmain(int argc,wchar_t** argv){
    if(argc!=3){std::cerr<<"usage: seat_runtime_test <cockpit.ac6mesh> <scratch dir>\n";return 2;}
    return run(argv[1],argv[2])?0:1;
}
