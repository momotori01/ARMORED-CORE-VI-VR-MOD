#include "xr.hpp"
#include "background_input.hpp"
#include "player_keys.hpp"
#include "gpu_wait.hpp"
#include "fine_follow.hpp"
#include "lens_effects.hpp"
#include "fit_choice.hpp"
#include "frame_cost.hpp"
#include "game_quality.hpp"
#include "narrow_view.hpp"
#include "pad_names.hpp"
#include "frame_clock.hpp"
#include "game_quality.hpp"
#include "log.h"
#include "steam_smoothing.hpp"
#include "window_mirror.hpp"
#include <charconv>
#include <cstring>
#include <Xinput.h>
#pragma comment(lib,"gdi32.lib")
namespace ac6 {
constexpr auto stereo=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
#define XR_TRY(expr) if(!ok((expr),#expr)) return false
bool Display::ok(XrResult r,const char* op) {
    // The positive ones are notices, not failures. XR_SESSION_LOSS_PENDING has its event.
    if(XR_SUCCEEDED(r)) return true;
    LOGE("OpenXR %s result=%d",op,int(r));
    lose(relink::End::lost);
#if !defined(AC6VR_FITTING) && !defined(AC6VR_SIMULATED_XR)
    // Wait/Begin/End failures can bypass the incomplete-frame path.
    voiceFocus=voiceInput=false;
    headset={};
    clearDamage();
#endif
    return false;
}
bool Display::setUiPlane(std::string_view mm){
    if(begun || mm.empty()) return false;
    int value[4]{};
    const char* at=mm.data();
    const char* end=at+mm.size();
    for(int i=0;i<4;++i){
        auto [next,ec]=std::from_chars(at,end,value[i]);
        if(ec!=std::errc{}) return false;
        if(i<3 && (next==end || *next!=',')) return false;
        at=next+(i<3);
    }
    auto [right,up,distance,width]=value;
    if(at!=end || right< -500 || right>500 || up< -500 || up>500 ||
       distance<1000 || distance>5000 || width<800 || width>5000) return false;
    uiOffset={right/1000.f,up/1000.f,(2000-distance)/1000.f};
    uiWidth=width/1000.f;
    return true;
}
#ifndef AC6VR_SIMULATED_XR
// AC6VR_PACED_TURN=4: for measurements, both loops in one run, every 4 s the other one.
static unsigned paceTurn(){
    static const unsigned seconds=[]{wchar_t v[4]{};const auto n=GetEnvironmentVariableW(L"AC6VR_PACED_TURN",v,4);return n && n<4?unsigned(std::min(std::max(_wtoi(v),0),99)):0u;}();
    return seconds;
}
static std::atomic<bool> paceWish{true}; // which loop the next frame has: the pump, until Insert or giveUp say otherwise
// Once a frame: SteamVR's motion smoothing needs the game's own loop. Only a change of the setting changes over: Insert stays what it is.
static void paceFollows(){
    static const bool follows=!paceTurn() && framelayer::setting(L"AC6VR_PACED").empty() && relink::steamRuntime();
    if(!follows) return;
    static smoothing::Watch watch;
    if(const auto a=watch.look(GetTickCount64())){
        using Is=smoothing::Answer::Is;
        paceWish=a->is!=Is::on;
        if(a->is==Is::unknown) LOGW("XR loop: SteamVR's motion smoothing is not known (%s): a thread of its own",a->why);
        else LOGI("XR loop: SteamVR's motion smoothing is %s",a->is==Is::on?"on: with the game, so that it can work":"off: a thread of its own");
    }
}
#endif
bool Display::wantsClock(){
#ifndef AC6VR_SIMULATED_XR
    // The pump, from the start of the program (xr_pace.hpp). A recorded check can change over with Insert (feel). AC6VR_PACED=0: no pump at all.
    return pace::chosen(framelayer::setting(L"AC6VR_PACED"),framelayer::direct(),framelayer::setting(L"AC6VR_WAIT_GPU")==L"1",pace::gaveUp);
#else
    return false;
#endif
}
// The part of open() that lives and dies with the headset: instance, session, controls and images.
// `found` is an instance that answered already (relink::Keeper), empty at the start of the game.
bool Display::connect(const ervr::Dx12Frame& f,relink::Link found) {
    lost=false;
    end_=relink::End::none;
    visibilityMask=nullptr;lensRead=false; // of this connection: the next headset has other lenses
    if(viewmode::desktop()){found.drop();return connectWindow(f);}
    const char* step="";
    if(!found.instance && !ok(relink::reach(wantsClock(),found,step),step)) return false;
    instance=found.instance;
    const XrSystemId system=found.system;
    bool paced=wantsClock() && found.clock;
    const bool masks=found.masks;
#if !defined(AC6VR_FITTING) && !defined(AC6VR_SIMULATED_XR)
    knowsWorn=found.presence;
    LOGI("Headset worn: %s",knowsWorn?"the headset tells":"by the session alone");
#endif
    if(wantsClock() && !paced) LOGW("XR loop: with the game: this runtime has no clock conversion");
    PFN_xrGetD3D12GraphicsRequirementsKHR requirements{};
    XR_TRY(xrGetInstanceProcAddr(instance,"xrGetD3D12GraphicsRequirementsKHR",
                                 reinterpret_cast<PFN_xrVoidFunction*>(&requirements)));
    XrGraphicsRequirementsD3D12KHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_D3D12_KHR};
    if(!requirements) return broken();
    XR_TRY(requirements(instance,system,&req));
    LUID luid=f.device->GetAdapterLuid();
    if(std::memcmp(&luid,&req.adapterLuid,sizeof(luid))!=0){
        LOGE("AC6 and headset are using different GPUs");
        return broken();
    }
    D3D12_FEATURE_DATA_FEATURE_LEVELS levels{1,&req.minFeatureLevel};
    if(FAILED(f.device->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS,&levels,sizeof(levels))) ||
       levels.MaxSupportedFeatureLevel<req.minFeatureLevel) return broken();
    XrGraphicsBindingD3D12KHR binding{XR_TYPE_GRAPHICS_BINDING_D3D12_KHR};
    binding.device=f.device;
    binding.queue=f.queue;
#ifndef AC6VR_SIMULATED_XR
    if(paced){
        pump=std::make_unique<pace::FramePump>();
        if(auto* const own=pump->queue(f.device)) binding.queue=own;
        else {
            pace::giveUp("no queue for the thread of its own");
            pump.reset();
            paced=false;
        }
    }
#endif
    XrSessionCreateInfo sc{XR_TYPE_SESSION_CREATE_INFO,&binding};
    sc.systemId=system;
    const XrResult made=xrCreateSession(instance,&sc,&session);
    framelayer::session(XR_SUCCEEDED(made));    // twice in vain with the layer of AC6VR_OFXR: the next one is tried without it
    if(!ok(made,"xrCreateSession")){
#ifndef AC6VR_SIMULATED_XR
        // The next try is without the pump. It costs nothing if that was not the reason: the headset would have stayed dark.
        if(paced && !pace::absent(made)) pace::giveUp("no session with a queue of its own",made);
#endif
        return false;
    }
    framelayer::hold(binding.device,binding.queue);     // a layer in between uses both until the instance is gone, the end of the game included
#ifndef AC6VR_SIMULATED_XR
    if(masks && XR_FAILED(xrGetInstanceProcAddr(instance,"xrGetVisibilityMaskKHR",reinterpret_cast<PFN_xrVoidFunction*>(&visibilityMask)))) visibilityMask=nullptr;
#else
    static_cast<void>(masks);
#endif
#ifndef AC6VR_SIMULATED_XR
    if(paced && !pump->open(instance,session,f.device)){
        pace::giveUp("the thread of its own did not start");
        lose(relink::End::lost); // looked for again, then without it
        return false;
    }
    if(paced){
        // A connection made again has the loop the last one had.
        paceFollows();
        if(paceWish) pump->begin();
        LOGI("XR loop: %s",paceWish?"a thread of its own":"with the game, the other one at hand");
    }
    toldTime=found.clock && pace::clockShift(instance,runtimeShift);
    LOGI("XR picture time: %s",toldTime?"known":"not known, a push is felt and heard at once");
#endif
    XrReferenceSpaceCreateInfo sp{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    sp.referenceSpaceType=XR_REFERENCE_SPACE_TYPE_LOCAL;
    sp.poseInReferenceSpace.orientation.w=1;
    XR_TRY(xrCreateReferenceSpace(session,&sp,&space));
    bindReset();
    uint32_t count=0;
    XR_TRY(xrEnumerateSwapchainFormats(session,0,&count,nullptr));
    std::vector<int64_t> formats(count);
    XR_TRY(xrEnumerateSwapchainFormats(session,count,&count,formats.data()));
    // The cabin is built for one format. A later connection has to offer the same.
    const auto offered=[&](DXGI_FORMAT candidate){return std::find(formats.begin(),formats.end(),candidate)!=formats.end();};
    if(format!=DXGI_FORMAT_UNKNOWN){
        if(!offered(format)){LOGE("XR no images of format=%d any more",int(format));return broken();}
    }else for(auto candidate:{DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,DXGI_FORMAT_B8G8R8A8_UNORM_SRGB,
                              DXGI_FORMAT_R16G16B16A16_FLOAT,DXGI_FORMAT_R8G8B8A8_UNORM}){
        if(offered(candidate)){
            format=candidate;
            break;
        }
    }
    if(format==DXGI_FORMAT_UNKNOWN) return broken();
    XrViewConfigurationView sizes[2]{{XR_TYPE_VIEW_CONFIGURATION_VIEW},{XR_TYPE_VIEW_CONFIGURATION_VIEW}};
    XR_TRY(xrEnumerateViewConfigurationViews(instance,system,stereo,2,&count,sizes));
    if(count!=2) return broken();
    queue=f.queue;
#ifndef AC6VR_SIMULATED_XR
    const bool pumped=pump && pump->paced();
#else
    constexpr bool pumped=false;
#endif
    LOGI("XR stereo sync=%s",waitOnCpu?"CPU fence":pumped?"own submit thread":paced?"queue of its own":"shared D3D12 queue");
    if(!ready && FAILED(f.device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&ready)))) return broken();
    if(!completedEvent) completedEvent=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    if(!completedEvent) return broken();
    for(int i=0;i<2;++i){
        // Again the size of the first connection, for which the cabin's depth was made.
        const auto& had=target[i].extent;
        const auto side=[](int32_t old,uint32_t wanted,uint32_t most){
            return !old?wanted:most?std::min(uint32_t(old),most):uint32_t(old);
        };
        if(!createChain(i,side(had.width,sizes[i].recommendedImageRectWidth,sizes[i].maxImageRectWidth),
                        side(had.height,sizes[i].recommendedImageRectHeight,sizes[i].maxImageRectHeight))) return false;
    }
    if(separate){
        if(!createChain(2,f.width,f.height)) return false;
        hasHud=true;
    }
    return true;
}
bool Display::connectWindow(const ervr::Dx12Frame& f){
    format=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    queue=f.queue;
    if(!ready && FAILED(f.device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&ready)))) return broken();
    if(!completedEvent) completedEvent=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    if(!completedEvent) return broken();
    // Said first: a size that cannot be had is not asked for again in every frame (fits()).
    target[0].extent={int32_t(f.width),int32_t(f.height)};
    // One picture each is enough: all is drawn and read on the game's queue, one after the other.
    for(int i:{0,2}){
        if(i==2 && !separate) break;
        const D3D12_RESOURCE_DESC to{D3D12_RESOURCE_DIMENSION_TEXTURE2D,0,f.width,f.height,1,1,format,{1,0},
                                     D3D12_TEXTURE_LAYOUT_UNKNOWN,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
        const D3D12_HEAP_PROPERTIES local{D3D12_HEAP_TYPE_DEFAULT};
        if(FAILED(f.device->CreateCommittedResource(&local,D3D12_HEAP_FLAG_NONE,&to,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,
                                                    IID_PPV_ARGS(own[i].ReleaseAndGetAddressOf())))) return broken();
        target[i].extent={int32_t(f.width),int32_t(f.height)};
        target[i].images.assign(1,{XR_TYPE_SWAPCHAIN_IMAGE_D3D12_KHR});
        target[i].images[0].texture=own[i].Get();
    }
    if(cockpit.ready() && !cockpit.fit(f.width,f.height)) return broken();  // the window has another size than before
    hasHud=separate;
    running=true;
    const auto& w=desktop::framing();
    const float aspect=float(f.width)/f.height;
    const auto half=w.half(aspect);
    LOGI("Display: desktop %ux%u, no headset is looked for. View %.1f x %.1f deg, %.1f below the aim",f.width,f.height,
         2*57.2958f*std::atan(half.x),2*57.2958f*std::atan(half.y),57.2958f*w.below(aspect));
    return true;
}
void Display::drop(bool closing){
    lost=true;
    // Whatever a half-finished frame held is void with the images.
    begun=traceTime=markerTime=lastDisplay=appliedChange=shift=0;
    copiedEyes=0;
    markerAtlas.Reset();
    transferHud={};
    leftSource={};
    instrumentSource=nullptr;
    hudPicture={};
    traceInput={};
    reportFace={};
    pauseFace={};
    skipShown=false;
    micFace={};
    pauseSync=false;
    running=paired=splitHeld=armedPad=false;
    unfollow();
    inhibitReset();
    viewKey={};
    resetFocus=recenter=true;
    localChanges.clear();
    for(int i=0;i<2;++i){hands[i]={};buttons[i]={};handGate[i]={};padZone[i]={};menuTap[i]={};seenTime[i]={};}
    menuPad.reset();
    menuOutput.reset();
    playPad.reset();
    chooser={};
    repair={};
    restartOnPad=false; // the next controllers say what they are
    pictureStep=0;
    silence={};
    visibilityMask=nullptr;
    cockpit.clearInput();
    cockpit.seat.cancel();
    keepSeat();
#if !defined(AC6VR_FITTING) && !defined(AC6VR_SIMULATED_XR)
    voiceFocus=voiceInput=false;
    headset={};
    clearDamage();
    rosterTime=0;
    seatKey={};
    submittedHands.reset();
#endif
    // The game's queue may still draw into the images, and a dead runtime may still hold the
    // frame thread. Then they are left to the end of the program: freeing them would end it now.
    bool idle=true;
#ifndef AC6VR_SIMULATED_XR
    lending=0;
    picture.forget();
    if(pump){
        if(!closing && end_==relink::End::lost && pump->paced() && pump->barren()) pace::giveUp("the connection ended before its first picture");
        pump->run(false);
        idle=pump->resting();
    }
    const bool resting=idle;
#endif
    // Before anything of the session goes. The game asks again each frame, so nothing is lost by it.
    if(session && idle) pulses.silence();
    idle=pulses.close(!idle) && idle;
    blit.WaitIdle();
    // Not when the program closes: the game may have let go of its queue by then. Unless the queue is kept for a layer in
    // between (frame_layer.hpp, hold): then it is still there to be asked, and the layer is not taken down under pictures
    // the GPU has not finished. Not for long: the program is closing.
    const bool kept=closing && framelayer::holds(queue);
    if((!closing || kept) && queue && ready && completedEvent){
        const auto value=++ticket;
        idle=SUCCEEDED(queue->Signal(ready,value)) && gpuWait(ready,value,completedEvent,kept?1000u:20000u).done && idle;
    }
#ifndef AC6VR_SIMULATED_XR
    if(pump && resting) pump->close(); // now: until here the GPU may still signal its events
#endif
    queue=nullptr;
    if(!idle){
        // The loader takes no second instance beside it: only another start of the game connects again.
        LOGE("OpenXR: the old connection is still in use and stays open; the game has to be started again for the headset");
        end_=relink::End::broken;
    }
    // With a layer in between every one of these calls goes through it, and it has threads and pictures of its own to
    // put away. A first line without the second one in the log: it never came back from one of them.
    const bool layered=idle && instance && framelayer::present();
    const auto closingAt=GetTickCount64();
    if(layered) LOGI("OpenXR: closing a connection that has the layer of pictures in between%s",closing?", at the end of the game":"");
    for(auto& c:target){
        if(c.handle && idle) xrDestroySwapchain(c.handle);
        c.handle={};
        c.images.clear();
        c.held=c.kept=false;
    }
    for(auto& r:own){if(!idle) static_cast<void>(r.Detach());r.Reset();}
    for(auto& h:gripSpace){if(h && idle) xrDestroySpace(h);h={};}
    if(space && idle) xrDestroySpace(space);
    if(session && idle) xrDestroySession(session);
    if(controls && idle) xrDestroyActionSet(controls);
    if(instance && idle) xrDestroyInstance(instance);
    if(layered) LOGI("OpenXR: closed in %llu ms",static_cast<unsigned long long>(GetTickCount64()-closingAt));
    // The device and the queue the session had: given back now that nobody can use them, or never (a connection left open).
    if(idle) framelayer::letGo(); else framelayer::abandon();
#ifndef AC6VR_SIMULATED_XR
    if(!idle) static_cast<void>(pump.release());
    pump.reset();
#endif
    space={};session={};controls={};instance={};
    stick=gripPose=pressure=pressureForce=leftStick=trigger=primary=secondary=click={};
    padAxis=padPress=menuButton=haptic=fingers=triggerTouch={};
    for(auto& a:thumbTouch) a={};
    attachedActions=false;
}
bool Display::open(const ervr::Dx12Frame& f,bool separateHud,const std::wstring& cabin,relink::Link found) {
    if(f.queue->GetDesc().Type!=D3D12_COMMAND_LIST_TYPE_DIRECT){found.drop();return broken();}
    wchar_t option[8]{};
    waitOnCpu=GetEnvironmentVariableW(L"AC6VR_WAIT_GPU",option,8)==1 && option[0]==L'1';
    separate=separateHud;
    if(!connect(f,found)) return false;
#if !defined(AC6VR_SIMULATED_XR) && !defined(AC6VR_FITTING)
    char plane[64]{};
    if(auto n=GetEnvironmentVariableA("AC6VR_UI_PLANE_MM",plane,sizeof(plane))){
        if(n>=sizeof(plane) || !setUiPlane({plane,n})) LOGW("Invalid AC6VR_UI_PLANE_MM");
        else LOGI("XR UI right=%.3f up=%.3f distance=%.3f width=%.3f",
                  uiOffset.x,uiOffset.y,2.f-uiOffset.z,uiWidth);
    }
#endif
#if !defined(AC6VR_SIMULATED_XR) && !defined(AC6VR_FITTING)
    // AC6VR_CABIN_SPARKS=0 keeps the red instruments and the blackout only.
    wchar_t sparksOff[2]{};
    if(GetEnvironmentVariableW(L"AC6VR_CABIN_SPARKS",sparksOff,2)!=1 || sparksOff[0]!=L'0')
        cockpit.original=[this](auto mesh){
            if(!attachDischarge(cockpit.sparks,mesh)) LOGW("Cabin sparks: not the stock cabin");
        };
#endif
    cockpit.monitorSettings=MonitorSettings::from(GetEnvironmentVariableW);
    cockpit.depthForWindow=!viewmode::desktop() && mirror::chosen().between();
    if(!cabin.empty() && !cockpit.open(f.device,std::max(target[0].extent.width,target[1].extent.width),
              std::max(target[0].extent.height,target[1].extent.height),format,cabin))
        LOGW("Cockpit resources unavailable, continuing with world only");
#ifndef AC6VR_SIMULATED_XR
    if(cockpit.ready() && !viewmode::desktop()){ // the place of the VR seat is that of a real head
        seatFile=SeatHomeFile{std::filesystem::path(cabin).parent_path()/L"AC6VR.seat.ini"};
        if(auto p=seatFile.load()){
            cockpit.seat.place(*p);
            LOGI("Seat home height=%.4f forward=%.4f",cockpit.seat.position.y,cockpit.seat.position.z);
        }
        deckFile=DeckFile{std::filesystem::path(cabin).parent_path()/L"AC6VR.decks.ini"};
        if(const auto to=deckFile.load();to && cockpit.deckMapped){
            cockpit.decks.place(*to);
            LOGI("Side decks left=%.4f right=%.4f",cockpit.decks.off[0],cockpit.decks.off[1]);
        }
    }
#endif
    if(viewmode::desktop()) cockpit.seat.place({}); // the picture on the screen stays where it was composed
#if !defined(AC6VR_SIMULATED_XR) && !defined(AC6VR_FITTING)
    wchar_t live[2]{};
    handsAuto=GetEnvironmentVariableW(L"AC6VR_HANDS",live,2)!=1 || live[0]!=L'0';
    wchar_t far_[8]{};
    if(const auto n=GetEnvironmentVariableW(L"AC6VR_NORMAL_HUD_M",far_,8);n && n<8)
        if(const float m=float(_wtof(far_));m>=1 && m<=500) screenAt=m;
    if(cockpit.ready()){
        auto enabled=[](const wchar_t* name){
            wchar_t value[2]{};
            return GetEnvironmentVariableW(name,value,2)==1 && value[0]==L'1';
        };
        cockpit.showPilot=cockpit.hasPilot() && enabled(L"AC6VR_BODY");
        cockpit.levers.toggle=enabled(L"AC6VR_TOGGLE");
        cockpit.levers.select(enabled(L"AC6VR_STICK_PITCH"),enabled(L"AC6VR_STICK_TURN"));
        filterBob=enabled(L"AC6VR_FILTER");
        sharpen=hasHud && enabled(L"AC6VR_SHARPEN");
        if(viewmode::desktop()) cockpit.levers.toggle=false; // windowHands() holds them
        if(enabled(L"AC6VR_STARTUP") && (gripSpace[0] || gripSpace[1] || viewmode::desktop())) cockpit.enableIgnition(true);
        LOGI("Cabin body=%d toggle=%d filter=%d gauges=%d startup=%d",cockpit.showPilot,
             cockpit.levers.toggle,filterBob,hasHud,cockpit.ignitionEnabled());
        LOGI("Right stick: %s looks up, %s to turn",cockpit.levers.pushUp?"push":"pull",cockpit.levers.twist?"twist":"tilt");
    }
#endif
    return blit.Ensure(f.device);
}

void Display::readLenses(){
    lensRead=true;
    char test[4]{};
    const auto n=GetEnvironmentVariableA("AC6VR_TEST_LENS",test,sizeof(test)); // degrees of a round lens, without a headset
    for(uint32_t i=0;i<2;++i){
        lens::Mesh mesh;
        if(n>0 && n<sizeof(test)) mesh=lens::round(float(std::clamp(atoi(test),20,80)));
        else if(visibilityMask){
            const auto ask=[&](XrVisibilityMaskKHR& m){return XR_SUCCEEDED(visibilityMask(session,stereo,i,XR_VISIBILITY_MASK_TYPE_HIDDEN_TRIANGLE_MESH_KHR,&m));};
            XrVisibilityMaskKHR m{XR_TYPE_VISIBILITY_MASK_KHR};
            if(ask(m) && m.vertexCountOutput>=3 && m.vertexCountOutput<60000 && m.indexCountOutput>=3 && m.indexCountOutput<60000){
                std::vector<XrVector2f> at(m.vertexCountOutput);
                mesh.index.resize(m.indexCountOutput);
                m.vertexCapacityInput=uint32_t(at.size());m.vertices=at.data();
                m.indexCapacityInput=uint32_t(mesh.index.size());m.indices=mesh.index.data();
                if(ask(m) && m.vertexCountOutput<=at.size() && m.indexCountOutput<=mesh.index.size()){
                    at.resize(m.vertexCountOutput);mesh.index.resize(m.indexCountOutput);
                    for(const auto& p:at) mesh.at.push_back({p.x,p.y});
                } else mesh={};
            }
        }
        LOGI("XR lens %u: %zu hidden triangles%s",i,mesh.index.size()/3,mesh.at.empty()||mesh.usable()?"":", not usable");
        lensOf[i].set(std::move(mesh));
    }
}
unseen::Rates::Lenses Display::lenses(const Pair& pair){
    if(!lensRead && !lost) readLenses();
    unseen::Rates::Lenses out;
    for(size_t i=0;i<2;++i){
        const auto& e=pair.eye[i];
        out.fov[i]={e.l,e.r,e.u,e.d};
        out.needs[i]=&lensOf[i].at(out.fov[i]);
        out.size[i]={uint32_t(target[i].extent.width),uint32_t(target[i].extent.height)};
        out.turn[i]=lensOf[i].turn();
    }
    return out;
}
bool Display::createChain(int i,uint32_t w,uint32_t h){
        uint32_t count=0;
        Chain& c=target[i];
        XrSwapchainCreateInfo ci{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        ci.width=w;
        ci.height=h;
        ci.sampleCount=ci.faceCount=ci.arraySize=ci.mipCount=1;
        ci.format=format;
        // Read once more after the drawing: for the window (window_mirror.hpp).
        ci.usageFlags=XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT|XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        if(XR_FAILED(xrCreateSwapchain(session,&ci,&c.handle))){
            // The headset comes first: as before the window's picture. That one asks the image itself.
            LOGW("XR chain %d: not to be read again",i);
            ci.usageFlags=XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
            XR_TRY(xrCreateSwapchain(session,&ci,&c.handle));
        }
        c.extent={int32_t(ci.width),int32_t(ci.height)};
        XR_TRY(xrEnumerateSwapchainImages(c.handle,0,&count,nullptr));
        if(!count) return false;
        c.images.resize(count,{XR_TYPE_SWAPCHAIN_IMAGE_D3D12_KHR});
        XR_TRY(xrEnumerateSwapchainImages(c.handle,count,&count,
               reinterpret_cast<XrSwapchainImageBaseHeader*>(c.images.data())));
        LOGI("XR chain %d %ux%u format=%d images=%u",i,ci.width,ci.height,int(format),count);
        return true;
}

void Display::bindReset(){
    XrActionSetCreateInfo si{XR_TYPE_ACTION_SET_CREATE_INFO};
    strcpy_s(si.actionSetName,"ac6vr");
    strcpy_s(si.localizedActionSetName,"AC6VR");
    if(XR_FAILED(xrCreateActionSet(instance,&si,&controls))) return;
    XrActionCreateInfo ai{XR_TYPE_ACTION_CREATE_INFO};
    strcpy_s(ai.actionName,"right_stick");
    strcpy_s(ai.localizedActionName,"Right stick");
    ai.actionType=XR_ACTION_TYPE_VECTOR2F_INPUT;
    if(XR_FAILED(xrCreateAction(controls,&ai,&stick))) return;
    XrActionSuggestedBinding binding{stick};
    if(XR_FAILED(xrStringToPath(instance,"/user/hand/right/input/thumbstick",&binding.binding))) return;
    const char* path[]={"/user/hand/left","/user/hand/right"};
    auto handAction=[&](const char* name,XrActionType type,XrAction* out){
        XrActionCreateInfo ci{XR_TYPE_ACTION_CREATE_INFO};
        strcpy_s(ci.actionName,name);
        strcpy_s(ci.localizedActionName,name);
        ci.actionType=type;
        ci.countSubactionPaths=2;ci.subactionPaths=handPath;
        return XR_SUCCEEDED(xrCreateAction(controls,&ci,out));
    };
    bool haveHands=XR_SUCCEEDED(xrStringToPath(instance,path[0],handPath)) &&
          XR_SUCCEEDED(xrStringToPath(instance,path[1],handPath+1)) &&
          handAction("grip_pose",XR_ACTION_TYPE_POSE_INPUT,&gripPose) &&
          handAction("pressure",XR_ACTION_TYPE_FLOAT_INPUT,&pressure) &&
          handAction("pressure_force",XR_ACTION_TYPE_FLOAT_INPUT,&pressureForce);
    bool haveButtons=haveHands &&
          handAction("left_stick",XR_ACTION_TYPE_VECTOR2F_INPUT,&leftStick) &&
          handAction("trigger",XR_ACTION_TYPE_FLOAT_INPUT,&trigger) &&
          handAction("primary",XR_ACTION_TYPE_BOOLEAN_INPUT,&primary) &&
          handAction("secondary",XR_ACTION_TYPE_BOOLEAN_INPUT,&secondary) &&
          handAction("click",XR_ACTION_TYPE_BOOLEAN_INPUT,&click) &&
          handAction("pad",XR_ACTION_TYPE_VECTOR2F_INPUT,&padAxis) &&
          handAction("pad_press",XR_ACTION_TYPE_BOOLEAN_INPUT,&padPress) &&
          handAction("menu",XR_ACTION_TYPE_BOOLEAN_INPUT,&menuButton);
    // The only output: what the hands feel (haptics.hpp).
    if(haveHands) handAction("haptic",XR_ACTION_TYPE_VIBRATION_OUTPUT,&haptic);
    if(haveHands) handAction("fingers",XR_ACTION_TYPE_FLOAT_INPUT,&fingers);
    if(haveHands) handAction("trigger_touch",XR_ACTION_TYPE_BOOLEAN_INPUT,&triggerTouch);
    if(haveHands){
        constexpr const char* names[]={"thumb_stick_touch","thumb_pad_touch","thumb_lower_touch","thumb_upper_touch"};
        for(int k=0;k<4;++k) handAction(names[k],XR_ACTION_TYPE_BOOLEAN_INPUT,&thumbTouch[k]);
    }
    const XrAction actions[]{stick,leftStick,gripPose,pressureForce,pressure,trigger,primary,secondary,click,
                             padAxis,padPress,menuButton,haptic,fingers,thumbTouch[0],thumbTouch[1],thumbTouch[2],thumbTouch[3],triggerTouch};
    static_assert(std::size(actions)==size_t(controllers::Act::Touch)+1);
    for(const auto& profile:controllers::profiles){
        XrInteractionProfileSuggestedBinding b{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
        if(XR_FAILED(xrStringToPath(instance,profile.name,&b.interactionProfile))) continue;
        std::vector<XrActionSuggestedBinding> bindings,extras,thumbs;
        for(const auto& c:profile.binds) for(int i=0;i<2;++i){
            XrPath control{};
            const auto action=(haveButtons || c.act==controllers::Act::RightStick)?actions[size_t(c.act)]:XrAction{};
            if(!action || !(c.hands>>i&1) ||
               XR_FAILED(xrStringToPath(instance,(std::string(path[i])+c.control).c_str(),&control))) continue;
            (c.act>=controllers::Act::ThumbStick && c.act<=controllers::Act::ThumbUpper?thumbs:c.extra?extras:bindings).push_back({action,control});
        }
        const size_t needed=bindings.size();
        bindings.insert(bindings.end(),extras.begin(),extras.end());
        const size_t previous=bindings.size();
        bindings.insert(bindings.end(),thumbs.begin(),thumbs.end());
        auto suggest=[&](size_t count){
            b.countSuggestedBindings=uint32_t(count);
            b.suggestedBindings=bindings.data();
            return count && XR_SUCCEEDED(xrSuggestInteractionProfileBindings(instance,&b));
        };
        // Never lose the controls over the vibration or a menu button, nor the right stick over the controls.
        if(suggest(bindings.size()) || (!thumbs.empty() && suggest(previous)) || (needed<previous && suggest(needed))) continue;
        if(!needed || bindings[0].action!=stick || !suggest(1)) LOGW("XR no binding for %s",profile.name);
    }
    XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    attach.countActionSets=1;
    attach.actionSets=&controls;
    attachedActions=XR_SUCCEEDED(xrAttachSessionActionSets(session,&attach));
    if(haveHands && attachedActions) for(int i=0;i<2;++i){
        XrActionSpaceCreateInfo ci{XR_TYPE_ACTION_SPACE_CREATE_INFO};
        ci.action=gripPose;ci.subactionPath=handPath[i];
        ci.poseInActionSpace.orientation.w=1;
        if(XR_FAILED(xrCreateActionSpace(session,&ci,gripSpace+i))) gripSpace[i]=XR_NULL_HANDLE;
    }
#ifdef AC6VR_SIMULATED_XR
    constexpr bool guard=false;
    const PFN_xrStopHapticFeedback stop=xrStopHapticFeedback;
#else
    constexpr bool guard=true;
    // The loader calls what it was given, and an old build of our paced test runtime gives nothing for this one.
    PFN_xrStopHapticFeedback stop{};
    if(XR_FAILED(xrGetInstanceProcAddr(instance,"xrStopHapticFeedback",reinterpret_cast<PFN_xrVoidFunction*>(&stop)))) stop=nullptr;
#endif
    if(!haptic || !attachedActions) return;
    // Called from the guard of pulses too, on a thread of its own: copies, nothing of this display.
    pulses.open([to=session,action=haptic,left=handPath[0],right=handPath[1],stop,tone=tones,feedback=holdFeedback](int hand,const haptics::Order& order){
        XrHapticActionInfo what{XR_TYPE_HAPTIC_ACTION_INFO};
        what.action=action;what.subactionPath=hand?right:left;
        if(order.kind==haptics::Order::Stop){if(stop) stop(to,&what);return;}
        XrHapticVibration v{XR_TYPE_HAPTIC_VIBRATION};
        v.amplitude=order.strength;v.duration=order.length;
        // The light motor of a gamepad spins fast: the upper of the two tones a Touch controller is made for.
        v.frequency=order.light?320.f:(order.tick || order.recenter)?(*tone)[size_t(hand&1)].load(std::memory_order_relaxed):XR_FREQUENCY_UNSPECIFIED;
        // Failure means no vibration (no motor, or focus lost), nothing else.
        const auto rc=xrApplyHapticFeedback(to,&what,reinterpret_cast<const XrHapticBaseHeader*>(&v));
        if(order.recenter){
            ++feedback->plays;
            if(rc!=XR_SUCCESS){++feedback->errors;feedback->result=int(rc);}
        }
    },guard);
}
void Display::tick(int hand,float strength,XrDuration length){
    if(hand==0 || hand==1) length=std::max(length,shortest[hand]);
    // Felt when the push is seen.
    const auto seen=picture::seen.load(std::memory_order_relaxed);
    pulses.tick(hand,strength,length,haptics::clock(),seen?seen-haptics::Nanos(fingerfeel::motorMs*1e6f):0);}
// Once a frame, in every view, right after xrSyncActions.
void Display::feel(bool live){
    const auto now=haptics::clock();
    auto asked=haptics::wish.take(now);
#ifdef AC6VR_SIMULATED_XR
    const bool there=simulatedFront && simulatedWorn;
#elif defined(AC6VR_FITTING)
    const bool there=background::focused(nullptr);
#else
    // A headset can say that it is off while its session goes on: nothing hums on the table then.
    const bool there=background::focused(nullptr) && headset.worn();
#endif
    if(quiet || !live || !there) asked={};
#if !defined(AC6VR_SIMULATED_XR) && !defined(AC6VR_FITTING)
    // A check with the headset that is recorded: Page Down goes round standard, heavy, light, to compare them (fingerfeel::steps). Both
    // hands say which: 2, 3 or 1 ticks. Nowhere else.
    static const bool check=[]{wchar_t v[3]{};return GetEnvironmentVariableW(L"AC6VR_HMD_RECORD",v,3)==1 && v[0]==L'1';}();
    if(check){
        const bool key=background::focused(nullptr) && (GetAsyncKeyState(VK_NEXT)&0x8000);
        if(key && !feelKey){
            fingerfeel::chosen=(fingerfeel::chosen+1)%int(std::size(fingerfeel::steps));
            feelTicks=fingerfeel::chosen+1;
            feelAt=now;
            LOGI("Key feel: %s",fingerfeel::now().name);
        }
        feelKey=key;
        // End: how finely the world is drawn (fine_follow.hpp). One tick: as the time allows, two: as with 2560 x 1440, three: every point.
        static bool fineKey=false;
        const bool finer=background::focused(nullptr) && (GetAsyncKeyState(VK_END)&0x8000);
        if(finer && !fineKey && fine::follows()){
            const int n=(fine::choice.load(std::memory_order_relaxed)+1)%fine::kChoices;
            fine::choice.store(n,std::memory_order_relaxed);
            feelTicks=n+1;
            feelAt=now;
            LOGI("Fineness: %s at=%llu",n==0?"as the time allows":n==1?"as 2560 x 1440":"every point",GetTickCount64());
        }
        fineKey=finer;
        // Page Up: how the edges of the world are smoothed (quality::edge). One tick: none, two: TempAA, three: SMAA.
        static bool edgeKey=false;
        const bool edge=background::focused(nullptr) && (GetAsyncKeyState(VK_PRIOR)&0x8000);
        if(edge && !edgeKey && quality::edge::byHand()){
            const int kind=quality::edge::next();
            feelTicks=kind+1;
            feelAt=now;
            LOGI("Edges: %s at=%llu",quality::edge::kinds[size_t(kind)].name,GetTickCount64());
        }
        edgeKey=edge;
        // Delete: the narrower projection (fit_choice.hpp). One tick: the whole one, two: the narrower one.
        static bool fitKey=false;
        const bool fit=background::focused(nullptr) && (GetAsyncKeyState(VK_DELETE)&0x8000);
        if(fit && !fitKey){
            const bool narrower=fitview::next();
            feelTicks=narrower?2:1;
            feelAt=now;
            LOGI("Projection: %s at=%llu",narrower?"narrower":"whole",GetTickCount64());
        }
        fitKey=fit;
        // F9: the game's blur of a boost (lens_effects.hpp). One tick: left out, two: as the game has it.
        static bool blurKey=false;
        const bool blur=background::focused(nullptr) && (GetAsyncKeyState(VK_F9)&0x8000);
        if(blur && !blurKey && lenseffects::requested()){
            const bool none=lenseffects::next();
            feelTicks=none?1:2;
            feelAt=now;
            LOGI("Zoom blur: %s at=%llu",none?"left out":"the game's",GetTickCount64());
        }
        blurKey=blur;
        // Insert: who hands the pictures to the headset (xr_pace.hpp). One tick: the game's own frame loop, two: a thread of its own.
        static bool loopKey=false;
        const bool loop=background::focused(nullptr) && (GetAsyncKeyState(VK_INSERT)&0x8000);
        if(loop && !loopKey && pump && !paceTurn()){
            const bool own=!paceWish && !pace::gaveUp;
            paceWish=own;
            feelTicks=own?2:1;
            feelAt=now;
        }
        loopKey=loop;
        if(feelTicks && now>=feelAt){
            --feelTicks;
            feelAt=now+220*haptics::ms;
            for(int i=0;i<2;++i) tick(i,fingerfeel::pushTick,25*haptics::ms);
        }
    }
#endif
    // The presence sensor may report "off" while the controller is
    // still in use. Only the game's rumble depends on it. The right
    // stick owns both the timer and its cue, on every fresh hold.
    const bool buzzing=live && viewKey.holding();
    if(buzzing && !holdReported){
        holdStart=holdFeedback->plays.load();
        holdErrors=holdFeedback->errors.load();
    }
    pulses.frame(asked,live,now,buzzing);
    if(buzzing!=holdReported){
        const unsigned errors=holdFeedback->errors.load()-holdErrors;
        LOGI("Recenter feedback: %s right strength=%.2f Hz=%.0f calls=%u errors=%u result=%d quiet=%d",
             buzzing?"begin":"end",haptics::Hand::holdStrength,(*tones)[1].load(),holdFeedback->plays.load()-holdStart,
             errors,errors?holdFeedback->result.load():0,int(quiet));
        holdReported=buzzing;
    }
    if(const auto r=rumbles.add(asked,std::max(pulses.level(0),pulses.level(1)),now);r && rumbleLines<400){
        ++rumbleLines;
        LOGI("Rumble: %.2f s, asked heavy=%.2f light=%.2f (mean %.2f %.2f), hands=%.2f, pictures=%u, late stops=%u at=%llu",
             double(r->length)/1e9,r->most.heavy,r->most.light,r->mean.heavy,r->mean.light,r->sent,r->pictures,pulses.lateStops(),
             GetTickCount64());
    }
}
void Display::sampleGrips(){
    constexpr XrSpaceLocationFlags placed=XR_SPACE_LOCATION_POSITION_VALID_BIT|XR_SPACE_LOCATION_POSITION_TRACKED_BIT|
                                          XR_SPACE_LOCATION_ORIENTATION_VALID_BIT|XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT;
    const auto ms=GetTickCount64();
    for(int i=0;i<2;++i){
        if(!gripSpace[i]) continue;
        XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO};
        get.action=gripPose;get.subactionPath=handPath[i];
        XrActionStatePose pose{XR_TYPE_ACTION_STATE_POSE};
        XrSpaceLocation location{XR_TYPE_SPACE_LOCATION};
        if(xrGetActionStatePose(session,&get,&pose)!=XR_SUCCESS || !pose.isActive) continue;
#if !defined(AC6VR_SIMULATED_XR) && !defined(AC6VR_FITTING)
        // Keep an active hand selected even through a tracking occlusion.
        // Sync alone does not establish that either control is still active.
        voiceInput=true;
#endif
        const bool located=XR_SUCCEEDED(xrLocateSpace(gripSpace[i],space,begun-shift,&location));
        const auto now=located?location.locationFlags&placed:XrSpaceLocationFlags{};
        const auto q=location.pose.orientation;
        const bool seen=now==placed && std::abs(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w-1)<.001f;
        const bool lever=cockpit.levers.side[i].latched || cockpit.detach.out(i);
        if(now!=placeFlags[i] && placeLines<200){
            // What a runtime says of a hand its cameras lose differs (docs/controllers.md).
            ++placeLines;
            LOGI("XR hand=%d place: valid=%d%d tracked=%d%d (position, orientation), on a lever=%d",i,
                 (now&XR_SPACE_LOCATION_POSITION_VALID_BIT)!=0,(now&XR_SPACE_LOCATION_ORIENTATION_VALID_BIT)!=0,
                 (now&XR_SPACE_LOCATION_POSITION_TRACKED_BIT)!=0,(now&XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT)!=0,lever);
        }
        placeFlags[i]=now;
        if(seen){seenTime[i]=begun;cockpit.handless=-1;}
        else if(!lever && !cockpit.armPanel.mask()) continue; // nothing it could go on with
        bool closed=false;
        for(auto a:{pressureForce,pressure}){
            get.action=a;
            XrActionStateFloat sample{XR_TYPE_ACTION_STATE_FLOAT};
            if(XR_SUCCEEDED(xrGetActionStateFloat(session,&get,&sample)) && sample.isActive){
                hands[i]={{},sample.currentState,seen,a==pressureForce};
                closed=true;
                break;
            }
        }
        if(!closed) continue;
        if(fingers){
            get.action=fingers;
            XrActionStateFloat felt{XR_TYPE_ACTION_STATE_FLOAT};
            if(XR_SUCCEEDED(xrGetActionStateFloat(session,&get,&felt)) && felt.isActive && felt.currentState>=0 && felt.currentState<=1)
                hands[i].fingers=felt.currentState;
        }
        hands[i].oriented=seen;
        hands[i].hold=holds[i];
        if(seen){hands[i].position=location.pose.position;hands[i].rotation=q;}
        else hands[i].unseen=std::max(.001f,float(double(begun-seenTime[i])*1e-9));
        if(!i && leftStick){
            get.action=leftStick;
            XrActionStateVector2f state{XR_TYPE_ACTION_STATE_VECTOR2F};
            if(XR_SUCCEEDED(xrGetActionStateVector2f(session,&get,&state)) && state.isActive){
                buttons[i].stickValid=true;
                buttons[i].stick=state.currentState;
            }
        }
        if(!trigger){hands[i]={};continue;}
        {
            get.action=trigger;
            XrActionStateFloat state{XR_TYPE_ACTION_STATE_FLOAT};
            if(XR_FAILED(xrGetActionStateFloat(session,&get,&state)) || !state.isActive ||
               !(state.currentState>=0 && state.currentState<=1)){hands[i]={};continue;}
            buttons[i].trigger=state.currentState;
        }
        hands[i].trigger=buttons[i].trigger;
        hands[i].stick=buttons[i].stick;
        auto pressed=[&](XrAction button,bool* valid=nullptr){
            get.action=button;
            XrActionStateBoolean state{XR_TYPE_ACTION_STATE_BOOLEAN};
            bool ok=button && XR_SUCCEEDED(xrGetActionStateBoolean(session,&get,&state)) && state.isActive;
            if(valid) *valid=ok;
            return ok && state.currentState;
        };
        buttons[i].primary=pressed(primary,&buttons[i].primaryValid);
        buttons[i].secondary=pressed(secondary,&buttons[i].secondaryValid);
        buttons[i].click=pressed(click,&buttons[i].clickValid);
        // No false thumbs-up on a missing path or a runtime with partial bindings.
        bool all=true,down=buttons[i].primary || buttons[i].secondary || buttons[i].click;
        for(auto a:thumbTouch){
            bool active=false;
            down|=pressed(a,&active);
            all&=active;
        }
        hands[i].thumb=down?1.f:all?0.f:-1.f;
        bool feels=false;
        const bool lies=pressed(triggerTouch,&feels) || buttons[i].trigger>.05f;
        hands[i].touch=feels?(lies?1.f:0.f):-1.f;
        if(const int now=feels?int(lies):-1;now!=touchWas[i] && touchLines<60){
            ++touchLines;
            LOGI("Trigger touch: hand=%d %s",i,feels?lies?"on":"off":"not felt");
            touchWas[i]=now;
        }
        const auto pad=samplePad(i);
        const int tap=menuTap[i].step(pad,ms,i);
        const bool out=cockpit.detach.out(i);
        // A wand with the stick on the glove: the place of the thumb flies, and with the menu button it is what it is on the mount.
        detachShift[i]=out && pad.present && !buttons[i].stickValid && (pad.menu || tap);
        controllers::face(padZone[i],pad,buttons[i].stickValid,cockpit.armPanel.mask()!=0 && !out,buttons[i],!i || questionUp,tap,out && !detachShift[i]);
        hands[i].stick=buttons[i].stick;
        hands[i].click=buttons[i].click;
        hands[i].primary=buttons[i].primary;
        hands[i].secondary=buttons[i].secondary;
    }
}
controllers::Pad Display::samplePad(int hand){
    controllers::Pad out;
    XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO};
    get.subactionPath=handPath[hand];
    auto down=[&](XrAction a,bool* there=nullptr){
        get.action=a;
        XrActionStateBoolean state{XR_TYPE_ACTION_STATE_BOOLEAN};
        const bool ok=a && XR_SUCCEEDED(xrGetActionStateBoolean(session,&get,&state)) && state.isActive;
        if(there) *there=ok;
        return ok && state.currentState;
    };
    out.menu=down(menuButton,&out.hasMenu);
    out.pressed=down(padPress);
    get.action=padAxis;
    XrActionStateVector2f at{XR_TYPE_ACTION_STATE_VECTOR2F};
    if(padAxis && XR_SUCCEEDED(xrGetActionStateVector2f(session,&get,&at)) && at.isActive){
        out.present=true;
        out.at=at.currentState;
    }
    return out;
}
// The question of a mission takes either thumb, wherever the hand is, so without a pose as well.
void Display::sampleChoice(){
    const bool up=questionUp && controllersLive();
    if(!up && chooser.idle()) return;
    choice::Thumb thumbs[2];
    for(int i=0;i<2;++i){
        XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO};
        get.action=i?stick:leftStick;
        if(!i) get.subactionPath=handPath[i];
        XrActionStateVector2f state{XR_TYPE_ACTION_STATE_VECTOR2F};
        const bool there=get.action && XR_SUCCEEDED(xrGetActionStateVector2f(session,&get,&state)) && state.isActive;
        thumbs[i]=choice::thumb(state.currentState,there,choiceZone[i],there?controllers::Pad{}:samplePad(i));
    }
    chooser.step(up,thumbs,menuPlay()?cockpit.plain && !gameMenu:traceMask()!=0 || cockpit.detach.any(),GetTickCount64());
    if(menuPlay() && menuOutput){chooser.mask(*menuOutput);chooser.put(*menuOutput);}
    else chooser.noPad();
    const int now=chooser.asking()?2+chooser.pressing():0;
    if(now!=choiceLogged && choiceLines<200){
        ++choiceLines;
        LOGI("Question of the mission: %s",!now?"gone":now==1?"left":now==3?"right":choiceLogged?"no answer pressed":"up");
    }
    choiceLogged=now;
}
// After the same sync as sampleGrips, but without a pose: a menu needs no hand in the cabin.
void Display::sampleMenu(){
    controllers::Raw raw[2]{};
    bool awake=false;
    for(int i=0;i<2;++i){
        XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO};
        get.subactionPath=handPath[i];
        auto down=[&](XrAction a){
            get.action=a;
            XrActionStateBoolean state{XR_TYPE_ACTION_STATE_BOOLEAN};
            return a && XR_SUCCEEDED(xrGetActionStateBoolean(session,&get,&state)) && state.isActive && state.currentState;
        };
        auto level=[&](XrAction a,float& value){
            get.action=a;
            XrActionStateFloat state{XR_TYPE_ACTION_STATE_FLOAT};
            if(!a || XR_FAILED(xrGetActionStateFloat(session,&get,&state)) || !state.isActive) return false;
            value=state.currentState;
            return true;
        };
        auto& r=raw[i];
        r.primary=down(primary);r.secondary=down(secondary);r.click=down(click);
        r.force=level(pressureForce,r.grip);
        if(!r.force) level(pressure,r.grip);
        r.gripTaken=gripTaken(i);
        awake|=level(trigger,r.trigger);
        r.pad=samplePad(i);
        // The sticks themselves: on a wand sampleGrips lends the thumb's place on the
        // pad to the stick, and here the same press is already a button.
        get.action=i?stick:leftStick;
        if(i) get.subactionPath=XR_NULL_PATH;
        XrActionStateVector2f state{XR_TYPE_ACTION_STATE_VECTOR2F};
        if(get.action && XR_SUCCEEDED(xrGetActionStateVector2f(session,&get,&state)) && state.isActive){
            r.stick=state.currentState;
            r.stickValid=true;
        }
    }
    const bool play=cockpit.plain && !gameMenu;
    if(awake) menuOutput=menuPad.read(raw,play);
    else menuPad.reset();
    if(awake && play) menuOutput=playPad.step(menuPress.flying(*menuOutput),raw,GetTickCount64());
    else playPad.reset();
    if(awake && !play){
        menuOutput=menuStick.step(*menuOutput,menuPaused,GetTickCount64());
        const auto pressed=menuPress.step(*menuOutput,ashore);
        menuOutput=pressed.pad;
        static unsigned lines=0;
        if((pressed.select || pressed.start) && lines++<200) LOGI("Stick pressed in outside a sortie: %s",pressed.select && pressed.start?"SELECT and START":pressed.select?"left, SELECT":"right, START");
        static bool told;
        if(!told){told=true;LOGI("Menu pad: either stick selects, the right one by a flick, held in the pause menu");}
    }else{
        menuStick.reset();
        if(!awake) menuPress.reset();
    }
}
// A hand at a lever, the seat lever or the ring squeezes for that, and a pointing hand at
// the start-up switches has its other fingers closed. Neither turns a page of a menu.
bool Display::gripTaken(int i) const {
    if(!paired || !cockpit.ready() || cockpit.cinema || cockpit.plain) return false;
    if(cockpit.starting() || cockpit.levers.side[i].latched || cockpit.seat.owner==i || cockpit.eject.owner==i) return true;
    if(!hands[i].tracked) return false;
    const Vec stick=plus(grips[i],{cockpit.decks.off[i],0,0});
    for(const XrPosef& at:{Pair::leaned(menuPose,menuTilt),menuPose}){
        const Vec d=minus(plus(hands[i].inSeat(at),cockpit.seat.position),stick);
        if(dot(d,d)<.15f*.15f) return true;
    }
    return atGrip(i);
}
// What is gripped in the cabin beside the sticks. With its stick on the glove the GRIP of a hand is a weapon, but not here (160):
// everything that a hand can take hold of has its line in this list, and is given the hand as LeverDetach::taking has it.
bool Display::atGrip(int i) const {
    if(!hands[i].tracked) return false;
    if(cockpit.leverHas(hands[i],i,stands(cockpit.seat.position))) return true;     // PITCH LOCK, LEVER POSITION SETTING
    const Vec raw=hands[i].inSeat(Pair::leaned(menuPose,menuTilt)),p=plus(raw,cockpit.seat.position);
    auto within=[](Vec d,float r){return dot(d,d)<r*r;};
    return within(minus(p,SeatHome::nearest(p)),SeatHome::capture) ||
           within(minus(p,plus(EjectHandle::grip,Pilot::seated(cockpit.seat.position,bodysize::scale()).seat)),EjectHandle::capture);
}
options::Set Display::settings() const {
    options::Set s;
    const bool cabin=cockpit.ready() && !cockpit.plain;
    s.there[options::Body]=cabin && cockpit.hasPilot() && !(cockpit.starting() && cockpit.showPilot && !cockpit.hasGloves());
    s.there[options::Toggle]=s.there[options::StickPitch]=s.there[options::StickTurn]=cabin && attachedActions;
    s.there[options::StickDetach]=s.there[options::SenseLeft]=s.there[options::SenseRight]=s.there[options::StickTurn];
    s.there[options::AllyTag]=cabin;
    s.there[options::SeeThrough]=cabin;
    s.there[options::Filter]=cabin;
    s.there[options::Startup]=cabin && (gripSpace[0] || gripSpace[1] || viewmode::desktop());
    s.on[options::Body]=cockpit.showPilot;
    s.on[options::Toggle]=cockpit.levers.toggle;
    s.on[options::StickPitch]=cockpit.levers.pushUp;
    s.on[options::StickTurn]=cockpit.levers.twist;
    s.on[options::Filter]=filterBob;
    s.on[options::Startup]=startupNext.value_or(cockpit.ignitionEnabled());
    s.on[options::Voice]=cockpit.voice.enabled;
    s.on[options::Mute]=cockpit.voice.mute;
    s.on[options::Volume]=uint8_t(std::lround(std::clamp(cockpit.voice.volume,0.f,1.f)*100));
    options::fill(s);
    return s;
}
bool Display::change(int row,int value){
    const bool on=value!=0;
    if(begun) return false;
    // The switch and the knob of the cabin, for the view without one.
    if(row==options::Voice) cockpit.voice.set(on);
    else if(row==options::Mute) cockpit.voice.mute=on;
    else if(row==options::Volume) cockpit.voice.volume=std::clamp(value/100.f,0.f,1.f);
    else if(!cockpit.ready()) return false;
    else if(row==options::Body && cockpit.hasPilot()) cockpit.showPilot=on;
    else if(row==options::Filter) filterBob=on;
    else if(row==options::Startup) startupNext=on;
    else if(row==options::StickPitch) cockpit.levers.select(on,cockpit.levers.twist);   // a changed way counts from the next grip
    else if(row==options::StickTurn) cockpit.levers.select(cockpit.levers.pushUp,on);
    else if(row==options::Toggle && cockpit.levers.toggle!=on){
        cockpit.clearInput(armedPad);
        cockpit.levers.toggle=on;
    }
    return true;
}
void Display::look(bool plain,bool japanese){
    noticeJapanese=japanese;
    if(begun || cockpit.plain==plain) return;
    pulses.silenceGame();
    cockpit.look(plain);
    if(plain) cockpit.hush();   // on a monitor nothing else would
    sortieCabin=armedPad=false;
    menuPad.reset();
    playPad.reset();
    menuOutput.reset();
    inhibitReset();
    LOGI("View: %s",plain?"the game's own":"the cockpit");
}
void Display::menus(bool open,bool paused,bool noFlight){
    if(begun) return;
    menuPaused=paused;
    ashore=noFlight;
    if(open==gameMenu) return;
    pulses.silenceGame();
    gameMenu=cockpit.menuUp=open;
    menuAsked=open && menuAskedAt && GetTickCount64()-menuAskedAt<1500;
    for(auto& g:handGate) g.pressesRest();      // SELECT and START of a film are no assault boost and no target assist after it
    // In the game's own view the controllers were a gamepad before, and stay it: what is held stays held.
    if(!cockpit.plain){menuPad.reset();if(!open) menuOutput.reset();}
    if(armLines<200){++armLines;LOGI("Game menu=%d, controllers as a gamepad=%d",open,open && controllersLive());}
}
// The levers go live by themselves once both eyes show the cabin. Whatever a hand
// already holds then must be let go first, as after F11. Without a hand in sight nothing
// changes, for a player with a gamepad only.
void Display::autoArm(){
    if(followed || cockpit.plain || !handsAuto || handsOff || armedPad || !paired || !(hands[0].tracked || hands[1].tracked) || !cockpit.ready() ||
       cockpit.cinema || (cockpit.starting() && !cockpit.cut.on) || (cockpit.damageState()==2 && !(cockpit.reboot.active && !cockpit.reboot.queued))) return;
    const Levers held=cockpit.levers;
    cockpit.clearInput();
    cockpit.levers.keepEarly(held);
    cockpit.levers.seen();
    armedPad=true;
    if(armLines<200){++armLines;LOGI("VR lever output=1, both eyes show the cabin");}
    static bool told;     // the launcher looks for these words in the add-on: which explanation is the right one (126)
    if(!told){told=true;LOGI("Stick buttons: lower=quick boost, jump; upper=the shoulder weapons");}
}
// Which table the runtime chose. A controller it does not know leaves the hand empty.
void Display::logControllers(){
    for(int i=0;i<2;++i){
        XrInteractionProfileState state{XR_TYPE_INTERACTION_PROFILE_STATE};
        char name[XR_MAX_PATH_LENGTH]{};
        uint32_t n=0;
        if(!handPath[i] || XR_FAILED(xrGetCurrentInteractionProfile(session,handPath[i],&state))) continue;
        if(state.interactionProfile) xrPathToString(instance,state.interactionProfile,sizeof(name),&n,name);
        LOGI("XR controller hand=%d %s",i,n?name:"none");
        shortest[i]=XrDuration(controllers::shortest(name))*1'000'000;
        (*tones)[size_t(i)]=std::strstr(name,"/valve/")?fingerfeel::valveTone:float(XR_FREQUENCY_UNSPECIFIED);
        holds[i]=handhold::of(name,i);
        if(!i) padnames::leftIsB()=padnames::leftB(name);
        if(i) restartOnPad=std::strstr(name,"/htc/vive_controller") || std::strstr(name,"/microsoft/motion_controller");
    }
}
void Display::keepSeat(){
    if(cockpit.decks.moved() && deckFile.enabled()){
        if(deckFile.save(cockpit.decks.want)) LOGI("Side decks saved left=%.4f right=%.4f",cockpit.decks.want[0],cockpit.decks.want[1]);
        else LOGW("The place of the side decks could not be saved");
    }
    if(!cockpit.seat.moved()) return;
    const auto p=cockpit.seat.position;
    if(!seatFile.enabled()) return;
    if(seatFile.save(p)) LOGI("Seat home saved height=%.4f forward=%.4f",p.y,p.z);
    else LOGW("Seat home could not be saved");
}
// Edges only, a line per action of the pilot's hands. 0 left, 1 right.
void Display::logCabin(){
    const auto& c=cockpit;
    if(const bool split=splitLive();split!=splitShown){
        splitShown=split;
        if(splitLines<200){++splitLines;LOGI("Gauges in the cockpit only=%d",split);}
    }
    if(c.seat.owner!=logged.seat){
        logged.seat=c.seat.owner;
        LOGI("Seat lever hand=%d height=%.4f forward=%.4f",logged.seat,c.seat.position.y,c.seat.position.z);
    }
    if(c.gripPick.pitch!=logged.pitch){
        logged.pitch=c.gripPick.pitch;
        LOGI("Lever PITCH LOCK hand=%d angle=%.3f",logged.pitch,c.gripPick.angle);
    }
    if(c.deckPick.hand!=logged.decks){
        logged.decks=c.deckPick.hand;
        LOGI("Lever LEVER POSITION SETTING hand=%d angle=%.3f",logged.decks,c.deckPick.angle);
    }
    if(c.eject.owner!=logged.ring){
        logged.ring=c.eject.owner;
        LOGI("Ejection ring hand=%d",logged.ring);
    }
    if(c.eject.pulse!=logged.pull){
        logged.pull=c.eject.pulse;
        if(logged.pull>=0) LOGI("Ejection ring pulled hand=%d, system menu requested",logged.pull);
    }
    if(const int hand=c.panelButtons.by[PanelButtons::System];hand!=logged.system){
        logged.system=hand;
        if(hand>=0) LOGI("SYSTEM button: menu requested, hand=%d",hand);
    }
    // The words before the colon are what the launcher looks for in this file: which of its explanations is the right one (145).
    if(c.cut.on!=logged.cut || (c.cut.on && c.ignition.powered!=logged.lit)){
        if(c.cut.on && !c.ignition.powered) LOGI("REBOOT button: power off");
        else if(c.cut.on) LOGI("REBOOT button: starter after %.1f s",c.cut.seconds);
        else if(!logged.lit) LOGI("REBOOT button: ended without the starter, damage=%u sortie=%d",c.damageState(),!c.plain && !c.cinema);
        logged.cut=c.cut.on;
        logged.lit=c.cut.on && c.ignition.powered;
    }
    if(c.voice.mute!=logged.mute){
        logged.mute=c.voice.mute;
        LOGI("Allies muted: %s",logged.mute?"yes":"no");
    }
    using I=Ignition;
    int power=c.ignition.powered?1<<I::Starter:0;
    for(int k=0;k<I::switches;++k) if(c.ignition.travel[k]==1) power|=1<<k;
    if(c.ignitionEnabled() && power!=logged.power){
        logged.power=power;
        auto on=[&](int k){return power>>k&1;};
        LOGI("Cockpit start LEFT=%d PILOT=%d RIGHT=%d ARM=%d RDY=%d BATT=%d%d%d powered=%d",on(I::TabLeft),on(I::TabPilot),
             on(I::TabRight),on(I::Arm),on(I::Rdy),on(I::BattLeft),on(I::BattCentre),on(I::BattRight),on(I::Starter));
    }
}
bool Display::pollReset(){
    bool reset=false;
    pauseSync=false;
    menuOutput.reset();
    bool allowReset=resetFocus;
    bodyRequested=false;
    const bool wasF1=f1Held;
#if !defined(AC6VR_SIMULATED_XR) && !defined(AC6VR_FITTING)
    voiceInput=false;
    const auto sampleMs=GetTickCount64();
#endif
    hands[0]=hands[1]={};
    buttons[0]=buttons[1]={};
    buttons[0].stickValid=buttons[1].stickValid=false;
    rightThumb={};
    if(attachedActions){
        XrActiveActionSet active{controls,XR_NULL_PATH};
        XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};
        sync.countActiveActionSets=1;
        sync.activeActionSets=&active;
        XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO};
        get.action=stick;
        XrActionStateVector2f state{XR_TYPE_ACTION_STATE_VECTOR2F};
        const bool synced=xrSyncActions(session,&sync)==XR_SUCCESS;
        if(synced && xrGetActionStateVector2f(session,&get,&state)==XR_SUCCESS && state.isActive){
            buttons[1].stick=state.currentState;
            buttons[1].stickValid=true;
            rightThumb=aimlevel::Hand{state.currentState.x,state.currentState.y,0};
        }
        // This is independent of the game pad, menu, tracking of the hand
        // and Windows foreground window. A dashboard that takes XR input
        // away produces no active sample. Retain a completed request until
        // the next usable stereo pose, including across a loading frame.
        uint64_t us=uint64_t(haptics::clock()/1000);
#ifdef AC6VR_SIMULATED_XR
        us=simulatedViewUs.value_or(us);
#endif
        // A thumb that flies a stick on its glove turns the AC to the right with it: no view is asked for, nor half of one.
        if(sticksOff()) viewKey.wait();
        const bool held=viewKey.holding();
        const auto waited=viewKey.elapsed(us);
        if(!sticksOff() && viewKey.step(us,rightThumb)){
            resetView();
            LOGI("View reset by the right thumbstick after a 3 s hold (menu=%d movie=%d ride=%d)",gameMenu,cockpit.cinema,riding);
        }else if(held!=viewKey.holding()){
            LOGI("Recenter hold: %s (active=%d menu=%d movie=%d ride=%d) x=%.3f y=%.3f ms=%llu",
                 held?"interrupted":"started",int(rightThumb.has_value()),gameMenu,cockpit.cinema,riding,
                 rightThumb?rightThumb->x:0.f,rightThumb?rightThumb->y:0.f,waited/1000);
        }
        feel(synced);
        if(synced){
            pauseSync=true;
            if(cockpit.ready()) sampleGrips();
            padHands();
            // What the hands press in the dark is not for the menu when it can be worked, either: it has to be let go first.
            if(menuPlay() && !menuUnseen()) sampleMenu();
            else menuPad.reset();
            sampleChoice();
        } else {
            // The SteamVR dashboard may take XR input focus while the game
            // window is still foreground. Require a fresh arm after return.
            unfollow();
            allowReset=false;
            armedPad=false;
            armKey=true;
            cockpit.clearInput();
            chooser={};
            for(auto& t:menuTap) t={};
        }
    }
#if defined(AC6VR_FITTING) || defined(AC6VR_SIMULATED_XR)
    if(fitting){
        // A missing pose/action, or a dashboard interrupt, never releases
        // a held fitting button. Test the same grip sample as the toggle.
        auto edge=[&](int i,bool& held){
            const auto& h=hands[i];
            const auto& b=buttons[i];
            if(!allowReset || !h.tracked || !h.oriented || !finite(h.position) ||
               !(h.pressure>=0 && h.pressure<=1) || !b.primaryValid){
                held=true;
                return false;
            }
            auto lever=cockpit.levers.side[i];
            lever.update(h,grips[i],Pair::shifted(menuPose,cockpit.home),cockpit.levers.toggle);
            const bool pressed=b.primary && !held && !lever.latched &&
                               !cockpit.levers.side[i].latched;
            held=b.primary;
            return pressed;
        };
        bodyRequested=edge(0,fittingBody);
        if(edge(1,fittingPower)) cockpit.enableIgnition(!cockpit.ignitionEnabled());
        if(!allowReset || !buttons[0].secondary || !buttons[1].secondary) fittingExit=0;
        else if(!fittingExit) fittingExit=begun;
        if(!allowReset) inhibitReset();
        return allowReset && reset;
    }
#endif
#ifndef AC6VR_FITTING
    const auto menuNow=menuOutput.value_or(XINPUT_GAMEPAD{});
    const auto* asMenu=menuPlay()?&menuNow:nullptr;
    const auto deckPose=Pair::shifted(menuPose,cockpit.home);
#endif
#if defined(AC6VR_SIMULATED_XR) && !defined(AC6VR_FITTING)
    if(simulatedCheck) simulatedCheck(simulatedCheckContext,hands,buttons,cockpit.levers,deckPose,cockpit.aux,cockpit.ignition,asMenu,cockpit.detach.gloves(hands));
#endif
#if !defined(AC6VR_SIMULATED_XR) && !defined(AC6VR_FITTING)
    checkSwitchHand(hands,buttons,cockpit.levers,deckPose,sampleMs,cockpit.aux,cockpit.ignition,asMenu,cockpit.detach.gloves(hands));
    DWORD pid=0;
    GetWindowThreadProcessId(GetForegroundWindow(),&pid);
    voiceInput=voiceInput && pid==GetCurrentProcessId();
    if(!background::active()){
        const bool front=pid==GetCurrentProcessId();
        const auto t=GetTickCount64();
        if(frontAgain.step(pauseSync && voiceFocus && headset.worn(),front,t)) askForFront();
        if(frontLines<200){
            if(frontAgain.stuck(t)){++frontLines;LOGI("Another window is in front of the game: the hands have to wait");}
            if(const auto ms=frontAgain.lasted()){++frontLines;LOGI("The game is in front again after %llu ms",ms);}
        }
    }
    if(allowReset && pid==GetCurrentProcessId()){
        auto down=[](int key){return (GetAsyncKeyState(key)&0x8000)!=0;};
        // The keys made for trials do nothing in a player's game: F3 twice left the monitor dark until the next sortie.
        static const bool trialKeys=[]{
            wchar_t on[2]{};
            return GetEnvironmentVariableW(L"AC6VR_TRIAL_KEYS",on,2)==1 && on[0]==L'1';
        }();
        auto trial=[&](int key){return trialKeys && down(key);};
        trialInput(true,trial(VK_F6),trial(VK_F5),trial(VK_F4),trial(VK_F3));
        // F11 is the only way in where the hands do not come by themselves (AC6VR_HANDS=0).
        static const bool checking=playerkeys::check();
        auto checked=[&](int key){return checking && down(key);};
        reset|=localInput(true,down(VK_F1),checked(VK_F10),handsAuto?trial(VK_F11):down(VK_F11),checked(VK_F7));
    } else {
        allowReset=false;
        trialInput(false,false,false,false,false);
        localInput(false,false,false,false,false);
    }
#elif defined(AC6VR_SIMULATED_XR)
    trialInput(allowReset && simulatedKeys[0],simulatedKeys[6],simulatedKeys[7],simulatedKeys[8],simulatedKeys[9]);
    allowReset&=simulatedKeys[0];
    reset|=localInput(allowReset,simulatedKeys[1],simulatedKeys[3],simulatedKeys[4],simulatedKeys[5]);
#endif
    handsHeard=allowReset;
    if(allowReset) autoArm();
    else{
        // Another window or the dashboard has the controllers.
        menuOutput.reset();
        menuPad.reset();
        inhibitReset();
    }
    // LOCAL events are handled in start(), the recentre of the seat lever as well.
    return allowReset && reset && !(wasF1 && f1Held);
}
void Display::trialInput(bool foreground,bool boot,bool filter,bool cinema,bool damage){
    if(!foreground || cockpit.plain){
        ignitionKey=filterKey=cinemaKey=damageKey=true;
        return;
    }
    if(boot && !ignitionKey && cockpit.ready()){
        cockpit.damage=0;
        cockpit.cinema=false;
        armedPad=false;
        cockpit.enableIgnition(!cockpit.ignitionEnabled());
        LOGI("Cockpit startup test=%d",cockpit.ignitionEnabled());
    }
    if(filter && !filterKey && cockpit.ready()){
        filterBob=!filterBob;
        LOGI("Cockpit camera vibration filter=%d",filterBob);
    }
    if(cinema && !cinemaKey && cockpit.ready()){
        cockpit.cinema=!cockpit.cinema;
        cockpit.clearInput();
        armedPad=false;
        LOGI("Cinema preview=%d",cockpit.cinema);
    }
    if(damage && !damageKey && cockpit.ready() && !cockpit.cinema && !cockpit.starting()){
        cockpit.damage=(cockpit.damage+1)%3;
        cockpit.clearInput();
        armedPad=false;
        LOGI("Cabin damage preview=%u",cockpit.damage);
    }
    cinemaKey=cinema;
    damageKey=damage;
    ignitionKey=boot;
    filterKey=filter;
}
void Display::follow(const scene::Step& step){
    if(!cockpit.ready() || begun) return;
    playing=step.play;
    if(cockpit.covered!=step.window) LOGI("Tutorial window over the gauges=%d",step.window);
    cockpit.covered=step.window;
    if(!step.window) windowShown=false;
    if(step.cinema!=scene::Edge::none && cockpit.cinema!=(step.cinema==scene::Edge::on) && !viewmode::desktop()){
        // The same change as F4, which still works in between. The deck stays armed: pad()
        // is silent during a cut and every lever wants a fresh grip after it.
        cockpit.cinema=step.cinema==scene::Edge::on;
        cockpit.clearInput(armedPad);
        pulses.silenceGame();
        LOGI("Cinema from the game state=%d",cockpit.cinema);
    }
    cockpit.ride.dark=step.opening;
    if(riding!=step.riding){
        cockpit.ride.on=riding=step.riding;
        pulses.silenceGame();
        cockpit.clearInput(armedPad);   // as at a cinema: a fresh grip after it
        LOGI("Cutscene from the seat=%d, cabin starting=%d, opening of a sortie=%d",riding,cockpit.starting(),step.opening);
    }
    if(step.sortie){cockpit.forgetHud();cockpit.sortie();voicePower={};newAc=true;}
    if(cockpit.plain) return;   // no cabin to start: it is up when the pilot comes back to it
    sortieCabin=sortieCabin && cockpit.starting();
    if(step.sortie && startupNext){
        if(*startupNext!=cockpit.ignitionEnabled()) cockpit.enableIgnition(*startupNext);
        startupNext.reset();
    }
    if(cockpit.cinema || !cockpit.ignitionEnabled()) return;
    if(step.sortie){
        cockpit.damage=0;
        if(step.cold) cockpit.enableIgnition(true);
        else{
            // The AC has been running all along (docs/mission_start.md): the cabin is up,
            // also when the pilot was taken out before the switches were done.
            cockpit.ignition.running();
            cockpit.clearInput(armedPad);
        }
        sortieCabin=cockpit.starting();
        LOGI("Sortie: cold cabin=%d",sortieCabin);
    }
}
// One press of A on the player's gamepad, or of Z, and the pilot's hands start the cabin. Once per frame, before they are placed.
// Nothing else but the VR hands themselves starts it: no time, no hit (BACKLOG 161).
void Display::startPresses(int pad,int key){
    using W=desktop::StartPress::Wait;
    const float dt=pressAt && begun>pressAt?float(begun-pressAt)*1e-9f:0;
    if(const bool waits=starthold::waits();std::exchange(cockpit.awaited,waits)!=waits)
        LOGI("Start of the sortie: the squad is awaited=%d, cold cabin=%d",waits,cockpit.starting());
    pressAt=begun;
    pressSeen=cockpit.plain?0:GetTickCount64();
    const auto& r=cockpit.reboot;
    const auto waits=!cockpit.ready() || cockpit.plain?W::none:
                     r.active?r.ready && !r.queued?W::restart:W::none:
                     cockpit.starting() && !cockpit.ignition.powered && !cockpit.cut.on && !cockpit.awaited && cockpit.damageState()!=2?W::start:W::none;
    // A tutorial window has a button of its own to close it, which is not one for the cabin. One that waits unseen has not.
    const bool free=!gameMenu && !cockpit.cinema && !riding && !questioned() && (waits==W::restart || (playing && (!cockpit.covered || windowWaits())));
    const bool was=startPress.asked();
    startPress.step(waits,free,pad,key,dt);
    if(startPress.asked() && !was) LOGI("Start asked for by a press: after a shutdown=%d pad=%d key=%d",waits==W::restart,pad,key);
    if(startPress.overdue(W::start)){
        LOGW("Start asked for by a press: the hands did not get to the switches, started without them");
        cockpit.startWithoutHands();
    }
}
bool Display::localInput(bool foreground,bool f1,bool mode,bool enable,bool body){
    if(cockpit.plain) body=mode=false;   // keys of the cabin
    if(foreground){
        bodyRequested=body && !pilotKey && cockpit.ready() && cockpit.hasPilot();
        pilotKey=body;
        if(mode && !toggleKey && cockpit.ready()){
            cockpit.clearInput(armedPad);
            cockpit.levers.toggle=!cockpit.levers.toggle;
            LOGI("Cockpit grip toggle=%d",cockpit.levers.toggle);
        }
        toggleKey=mode;
        if(enable && !armKey && handsAuto && attachedActions){
            handsOff=!handsOff;
            cockpit.clearInput();
            armedPad=false;
            menuPad.reset();
            LOGI("VR controllers=%d",!handsOff);
        }else if(enable && !armKey && attachedActions && cockpit.ready() && !cockpit.cinema && cockpit.damageState()!=2 && !cockpit.starting()){
            cockpit.clearInput();
            armedPad=!armedPad;
            LOGI("VR lever output=%d",armedPad);
        }
        armKey=enable;
        // Not the right stick of a gamepad: pulled down it looks down, as in the game without this MOD.
        const bool edge=f1 && !f1Held;
        f1Held=f1;
        return edge;
    } else {
        armedPad=false;
        pilotKey=armKey=toggleKey=true;
        f1Held=true;
        cockpit.clearInput();
    }
    return false;
}
bool Display::events(){
    for(;;){
        XrEventDataBuffer data{XR_TYPE_EVENT_DATA_BUFFER};
        XrResult status=xrPollEvent(instance,&data);
        if(status==XR_EVENT_UNAVAILABLE) return running;
        if(!ok(status,"xrPollEvent") || data.type==XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING){
#if !defined(AC6VR_FITTING) && !defined(AC6VR_SIMULATED_XR)
            voiceFocus=false;
            headset={};
#endif
            if(data.type==XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING){
                LOGW("OpenXR instance loss pending");
                lose(relink::End::lost);
            }
            return false;
        }
        if(data.type==XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED){
            if(reinterpret_cast<XrEventDataInteractionProfileChanged*>(&data)->session==session){
                menuPad.reset();
                logControllers();
#if defined(AC6VR_FITTING) || defined(AC6VR_SIMULATED_XR)
                fittingBody=fittingPower=true;
                fittingExit=0;
#endif
            }
        }
        if(data.type==XR_TYPE_EVENT_DATA_VISIBILITY_MASK_CHANGED_KHR) lensRead=false;
        if(data.type==XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING){
            auto& change=*reinterpret_cast<XrEventDataReferenceSpaceChangePending*>(&data);
            if(change.session==session && change.referenceSpaceType==XR_REFERENCE_SPACE_TYPE_LOCAL &&
               change.changeTime>appliedChange &&
               std::find(localChanges.begin(),localChanges.end(),change.changeTime)==localChanges.end())
                localChanges.push_back(change.changeTime);
        }
#if !defined(AC6VR_FITTING) && !defined(AC6VR_SIMULATED_XR)
        // Its session is not looked at: SteamVR before 2.17 leaves it out.
        if(data.type==XR_TYPE_EVENT_DATA_USER_PRESENCE_CHANGED_EXT && knowsWorn){
            headset.presence(reinterpret_cast<XrEventDataUserPresenceChangedEXT*>(&data)->isUserPresent==XR_TRUE);
            LOGI("Headset worn: %d",int(headset.on()));
        }
#endif
        if(data.type!=XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) continue;
        auto state=reinterpret_cast<XrEventDataSessionStateChanged*>(&data)->state;
        LOGI("XR session state %d",int(state));
        resetFocus=state==XR_SESSION_STATE_FOCUSED || state==XR_SESSION_STATE_READY;
        if(!resetFocus) inhibitReset();
        if(state!=XR_SESSION_STATE_FOCUSED) pulses.silence();   // xrEndSession does not end a vibration everywhere
#if !defined(AC6VR_FITTING) && !defined(AC6VR_SIMULATED_XR)
        voiceFocus=state==XR_SESSION_STATE_FOCUSED;
        headset.state(state);
#endif
        if(state==XR_SESSION_STATE_READY && !running){
            XrSessionBeginInfo bi{XR_TYPE_SESSION_BEGIN_INFO};
            bi.primaryViewConfigurationType=stereo;
            XR_TRY(xrBeginSession(session,&bi));
#ifndef AC6VR_SIMULATED_XR
            if(pump && pump->paced()) pump->run(true);
#endif
            running=true;
            lastDisplay=0; // A stopped session has no frame deadline.
            recenter=true;
            localChanges.clear();
            appliedChange=0;
        } else if(state==XR_SESSION_STATE_STOPPING && running){
            armedPad=false;
            cockpit.clearInput();
#ifndef AC6VR_SIMULATED_XR
            if(pump) pump->run(false);
#endif
            XR_TRY(xrEndSession(session));
            running=false;
        } else if(state==XR_SESSION_STATE_EXITING || state==XR_SESSION_STATE_LOSS_PENDING){
            lose(state==XR_SESSION_STATE_EXITING?relink::End::left:relink::End::lost);
            return false;
        }
    }
}
void Display::rebootLine(XrTime now,std::wstring_view key){
    const auto& r=cockpit.reboot;
    const float dt=noticeAt && now>noticeAt?std::min(.1f,float(now-noticeAt)*1e-9f):0.f;
    noticeAt=now;
    const auto t=rebootNotice.step({true,r.active,r.ready,r.queued,r.progress},dt);
    if(!noticeText.empty() || t.line.empty()) return;
    noticeText=t.line;
    if(t.shown==RebootPanel::Ready) noticeText+=key;
    else if(const char* c=RebootPanel::below(t.shown);*c) for(noticeText+=L"   ";*c;++c) noticeText+=wchar_t(*c);
}
// The window has the game's own picture: what the HUD panel of the headset says goes over that. After everything that gives a text.
void Display::pagesOnWindow(const ervr::Dx12Frame& f,bool play){
    if(play) rebootLine(lastDisplay,byKeys?noticeJapanese?L"   Z 長押し：再起動":L"   HOLD Z: REBOOT":noticeJapanese?L"   A：再起動":L"   A: REBOOT");
    constexpr auto at=D3D12_RESOURCE_STATE_PRESENT;
    windowNotes.draw(f.device,f.queue,f.backBuffer,at,play?std::wstring_view(noticeText):std::wstring_view{},skipShown,play?voicemark::Face{}:micFace);
    windowLayer.window(f.device,f.queue,f.backBuffer,at,pauseFace,reportFace);
}
// The hands of the pilot, where the player has none of his own there: on the sticks as the pad moves them, and at the switches
// once a press has asked for the start, or for as long as a button is held (desktop_start.hpp).
// At a switch they are where that is seen. On a stick the cabin does not carry them along: they push it as far as the pad says.
void Display::followPad(const XINPUT_GAMEPAD& pad,bool hold,bool scan,const Stands& stands,float dt){
    const auto& panel=cockpit.ignition;
    const bool starter=cockpit.reboot.active?cockpit.reboot.ready && !cockpit.reboot.queued:panel.startEnabled && !panel.powered;
    const bool live=cockpit.handModelVisible() && !cockpit.starting() && !cockpit.inputPaused && !cockpit.reboot.active && cockpit.damageState()!=2;
    if(startPress.asked()) startHands.ask();
    // Held since before the squad was there: that asks for nothing.
    if(cockpit.awaited) staleHold=true;
    else if(!hold) staleHold=false;
    const auto to=startHands.step(panel,starter,live,hold && !staleHold,dt,stands.seen,scan,cockpit.decks);
    if(const bool on=cockpit.scan.automatic;std::exchange(scanWas,on)!=on) LOGI("AUTO SCAN: on=%d",on);
    for(int i=0;i<2;++i){
        hands[i]=to[i]?*to[i]:desktop::holding(i,pad,cockpit.levers,stands.level);
        buttons[i]={};
    }
}
// In the headset with the gamepad: no controller has been seen since the game began, or they lie there (lying_hands.hpp). The first
// one that is seen, or used again, has the cabin at once. For a start that a press has asked for they are there in any case, and then
// the player's own are back.
void Display::padHands(){
#if defined(AC6VR_SIMULATED_XR)
    const bool front=simulatedFront;
    const auto padNow=std::optional(simulatedPad),padMine=padNow;
    const bool plays=simulatedPadPlays;
#elif defined(AC6VR_FITTING)
    const bool front=false;
    const std::optional<XINPUT_GAMEPAD> padNow,padMine;
    const bool plays=false;
#else
    const bool front=background::focused(nullptr);
    const auto padNow=padSeen(),padMine=padOwn();
    const bool plays=padPlays();
#endif
#if defined(AC6VR_SIMULATED_XR)
    const bool key=simulatedStartKey;
#elif defined(AC6VR_FITTING)
    const bool key=false;
#else
    const bool key=menuinput::key(int(MapVirtualKeyW(desktop::startKey,MAPVK_VK_TO_VSC)),GetTickCount64());
#endif
    const int a=front && padMine?int((padMine->wButtons&XINPUT_GAMEPAD_A)!=0):-1,z=front?int(key):-1;
    cockpit.starterKey(a>0 || z>0);
    startPresses(a,z);
    pushing=startPress.asked() || (pushing && startHands.away());
    const bool lie=lying.step(hands,padNow.value_or(XINPUT_GAMEPAD{}),padNow && front && plays,begun);
    const bool on=((pushing && !gameMenu) || ((lie || (cockpit.handless>=noHand && !armedPad)) && padNow && handsAuto && !handsOff)) &&
                  front && cockpit.ready() && !cockpit.plain && !cockpit.cinema && !riding;
    if(!on){
        // What those hands held is not for the ones that come now.
        if(followed){unfollow();cockpit.clearInput();}
        return;
    }
    if(!std::exchange(followed,true)){
        followToggle=std::exchange(cockpit.levers.toggle,false);    // as on the monitor: they hold them
        cockpit.clearInput();
        armedPad=false;                         // autoArm() gives it back with the real hands
        static unsigned lines;
        if(lines<20){++lines;LOGI("Hold View: the switches in the headset, the hands follow the gamepad (controllers lie there=%d)",lie);}
    }
    const float dt=handsAt?float(begun-handsAt)*1e-9f:0;
    handsAt=begun;
    // The buttons are the game's own in its menus.
    const auto pad=gameMenu || !padNow?XINPUT_GAMEPAD{}:*padNow;
    const bool scan=(pad.wButtons&XINPUT_GAMEPAD_DPAD_DOWN) && desktop::scanPad(desktop::keyTable());
    followPad(pad,(startPress.asked() && !gameMenu) || (pad.wButtons&desktop::startButton),scan,stands(cockpit.home),dt);
#if !defined(AC6VR_SIMULATED_XR) && !defined(AC6VR_FITTING)
    voiceInput=true;                            // somebody is there: the restart after a shutdown goes by it
#endif
}
void Display::windowHands(){
    bool key=false;
    const float dt=handsAt?float(begun-handsAt)*1e-9f:0;
    handsAt=begun;
#if defined(AC6VR_SIMULATED_XR)
    const auto pad=simulatedPad;
    const auto padNow=std::optional(simulatedPad);
    key=simulatedStartKey;
#elif defined(AC6VR_FITTING)
    const XINPUT_GAMEPAD pad{};
    const std::optional<XINPUT_GAMEPAD> padNow;
#else
    const auto padNow=padSeen();        // nobody has VR hands here: all of it is the player's
    auto pad=padNow.value_or(XINPUT_GAMEPAD{});
    const auto turn=turning.step(windowAim,dt);
    if(windowFront){
        // Z by its letter, wherever the keyboard has it. Of Windows as well: without it no player with a keyboard starts.
        key=menuinput::key(int(MapVirtualKeyW(desktop::startKey,MAPVK_VK_TO_VSC)),GetTickCount64()) || (GetAsyncKeyState(desktop::startKey)&0x8000);
        // A pad that lies still: the player may have the keyboard. The mouse is seen by what it does to the aim, but only
        // for a player who has the keyboard: a target lock turns the AC of the other one, too.
        const auto still=[](SHORT v){return std::abs(int(v))<8000;};
        if(!pad.wButtons && !pad.bLeftTrigger && !pad.bRightTrigger && still(pad.sThumbLX) && still(pad.sThumbLY) &&
           still(pad.sThumbRX) && still(pad.sThumbRY)){
            const auto keys=desktop::keysSeen();
            byKeys|=keys.wButtons || keys.bLeftTrigger || keys.bRightTrigger || keys.sThumbLX || keys.sThumbLY;
            if(byKeys) pad=keys;
            if(byKeys){pad.sThumbRX=SHORT(turn.x*32767);pad.sThumbRY=SHORT(desktop::thumbFor(cockpit.levers,turn.y)*32767);}
        }else byKeys=false;
    }
    if(!padNow) byKeys=true;    // there is nothing else
#endif
    startPresses(windowFront && padNow?int((padNow->wButtons&XINPUT_GAMEPAD_A)!=0):-1,windowFront?int(key):-1);
    // The button is the game's own in its menus, and nobody's while another window is in front.
    // Before the first start one new press of Z does all of it (startPresses()): one that was down since before is none.
    const bool cold=cockpit.starting() && !cockpit.ignition.powered && !cockpit.cut.on;
    const bool held=((key && !cold) || startPress.asked() || (pad.wButtons&desktop::startButton)) && !gameMenu && windowFront;
    // The button the player scans with, held: AUTO SCAN. Its press alone is the game's own scan.
    const bool scan=(pad.wButtons&XINPUT_GAMEPAD_DPAD_DOWN) && !gameMenu && windowFront &&
                    (byKeys?desktop::scanKey(desktop::keyTable())>0:desktop::scanPad(desktop::keyTable()));
    followPad(pad,held,scan,stands(cockpit.home),dt);
}
std::optional<Tracking> Display::startWindow(float aspect){
    if(lost){
#if !defined(AC6VR_FITTING) && !defined(AC6VR_SIMULATED_XR)
        clearDamage();
#endif
        return {};
    }
#ifdef AC6VR_SIMULATED_XR
    const XrTime now=newest+16'666'667;    // a test's pictures come at 60 a second, however long WARP takes for them
#else
    LARGE_INTEGER t{},hz{};
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&hz);
    const XrTime now=t.QuadPart/hz.QuadPart*1'000'000'000+t.QuadPart%hz.QuadPart*1'000'000'000/hz.QuadPart;
#endif
    begun=std::max(now,newest+1);
    picture::seen=0;
    newest=begun;
    instrumentSource=nullptr;
    hudPicture={};
    if(lastDisplay) longestInterval=std::max(longestInterval,begun-lastDisplay);
    lastDisplay=begun;
    copiedEyes=0;
    Tracking sample;
    sample.time=begun;
    sample.aspect=aspect;
    desktop::place(sample.eyes,{0,0,0,1},aspect); // camera.cpp turns them to the aim of the frame that is drawn
    sample.recenter=std::exchange(recenter,false);
    sample.filterBob=filterBob;
    // Always, as in the headset from 42c on: there is no switch for it there any more.
    [](auto& to){if constexpr(requires{to.aimFollow;}) to.aimFollow=true;}(sample);
    if(sample.recenter){
        cockpit.clearInput();
        startHands.clear();
        menuPose={{0,0,0,1},{0,0,-2}};
        menuTilt={0,0,0,1};
    }
#if !defined(AC6VR_FITTING) && !defined(AC6VR_SIMULATED_XR)
    // What a session says of a headset, for a picture that is always there: the damage and the restart after a
    // shutdown go by it.
    voiceFocus=voiceInput=pauseSync=true;
    windowFront=background::focused(nullptr);
#endif
    windowHands();
    logCabin();
    sample.home=cockpit.seat.position;
    return sample;
}
std::optional<Tracking> Display::start(float aspect,bool* trackingGap){
    if(trackingGap) *trackingGap=false;
    if(begun) return {};
    menuOutput.reset(); // of the last frame, and none without a new sample
    if(viewmode::desktop()) return startWindow(aspect);
    if(lost || !events()){
        if(!lost && silence.over(GetTickCount64(),relink::runtimeThere)){
            LOGW("XR: the runtime is gone, while the session was stopped");
            lose(relink::End::lost);
        }
        menuPad.reset();
#if !defined(AC6VR_FITTING) && !defined(AC6VR_SIMULATED_XR)
        clearDamage();
#endif
        return {};
    }
    silence={};
    XrFrameState fs{XR_TYPE_FRAME_STATE};
    XrResult result=XR_SUCCESS;
    framecost::cpu(framecost::Cpu::begin);
#ifndef AC6VR_SIMULATED_XR
    if(pump && running){
        if(const auto turn=paceTurn()) paceWish=(GetTickCount64()/1000/turn)&1;
        paceFollows();
        if(pace::gaveUp) paceWish=false;
        if(const bool wish=paceWish;wish!=pump->paced() && (wish || !pump->away()) && pump->lead(wish)){
            picture.forget();
            lending=0;
            LOGI("XR loop: %s at=%llu",wish?"a thread of its own":"with the game",GetTickCount64());
        }
    }
    if(pump && pump->paced()){
        result=pump->waitFrame(fs);
        if(result==XR_TIMEOUT_EXPIRED || !ok(result,"paced frame")) return {};
    }else
#endif
    {
        XrFrameWaitInfo wait{XR_TYPE_FRAME_WAIT_INFO};
        if(!ok(xrWaitFrame(session,&wait,&fs),"xrWaitFrame")) return {};
        XrFrameBeginInfo bi{XR_TYPE_FRAME_BEGIN_INFO};
        result=xrBeginFrame(session,&bi);
        if(result!=XR_FRAME_DISCARDED && !ok(result,"xrBeginFrame")) return {};
    }
    framecost::cpu(framecost::Cpu::wait);
    begun=fs.predictedDisplayTime+shift;
    if(!lastDisplay && newest && begun<=newest){
        // First frame of a new connection. Markers, the body and the seat refuse a time that went back.
        const auto on=newest+1'000'000'000;
        LOGI("XR clock of the new runtime moved by %lldns",on-begun);
        shift+=on-begun;
        begun=on;
    }
    // Later in a connection: the same time again, or an earlier one (frame_clock.hpp). Such a frame is ended without a
    // picture of its own; when it goes on like that the clock has moved, and ours goes on from the last frame.
    const auto timeStep=frameclock::state.step(begun,lastDisplay,fs.predictedDisplayPeriod,shift);
    const bool stale=timeStep==frameclock::Step::stale;
    if(timeStep==frameclock::Step::moved) LOGW("XR display time stayed behind: our clock goes on from the last frame, %.3fms a refresh",fs.predictedDisplayPeriod*1e-6);
    newest=std::max(newest,begun);
    instrumentSource=nullptr;
    hudPicture={};
    if(result==XR_FRAME_DISCARDED) ++discarded;
    displayPeriod=fs.predictedDisplayPeriod;
    fine::display(displayPeriod);
#ifndef AC6VR_SIMULATED_XR
    picture::seen=toldTime?fs.predictedDisplayTime-runtimeShift:0;
#endif
    if(lastDisplay && displayPeriod>0 && begun>lastDisplay){
        const auto interval=begun-lastDisplay;
        longestInterval=std::max(longestInterval,interval);
        if(!pictureStep) pictureStep=displayPeriod;
        pictureStep+=(std::clamp(interval,displayPeriod,3*displayPeriod)-pictureStep)/8;
        if(interval>displayPeriod+displayPeriod/2) ++late;
    }
    if(!stale) lastDisplay=begun;
    copiedEyes=0;
    const bool manual=pollReset();
    // Runtime origin changes survive an invalid frame. A key edge
    // observed without a displayable stereo pose must not fire on recovery.
    std::erase_if(localChanges,[&](XrTime t){
        if(t>begun-shift) return false;
        appliedChange=std::max(appliedChange,t);
        recenter=true;
        return true;
    });
    if(stale || !fs.shouldRender){inhibitReset();if(!stale) ++suppressed;finish();return {};}
    XrViewLocateInfo vi{XR_TYPE_VIEW_LOCATE_INFO};
    vi.viewConfigurationType=stereo;
    // The head of the moment the picture is seen. The hands are placed for the open frame, which is when they are drawn.
    vi.displayTime=begun-shift+XrDuration(pictureAhead)*pictureStep;
    vi.space=space;
    XrViewState state{XR_TYPE_VIEW_STATE};
    uint32_t n=0;
    Tracking sample;
    sample.time=begun;
    sample.aspect=aspect;
    constexpr auto flags=XR_VIEW_STATE_ORIENTATION_VALID_BIT|XR_VIEW_STATE_POSITION_VALID_BIT|
                         XR_VIEW_STATE_ORIENTATION_TRACKED_BIT|XR_VIEW_STATE_POSITION_TRACKED_BIT;
    const XrResult locate=xrLocateViews(session,&vi,&state,2,&n,sample.eyes);
    constexpr auto tracked=XR_VIEW_STATE_ORIENTATION_TRACKED_BIT|XR_VIEW_STATE_POSITION_TRACKED_BIT;
    if(trackingGap && locate==XR_SUCCESS && n==2 && (state.viewStateFlags&tracked)!=tracked)
        *trackingGap=true;
    if(!ok(locate,"xrLocateViews") ||
       n!=2 || (state.viewStateFlags&flags)!=flags ||
       !valid(sample.eyes[0]) || !valid(sample.eyes[1])){
        inhibitReset();
        ++gaps;
        finish();
        return {};
    }
    sample.recenter=recenter || manual;
    sample.cinema=cockpit.cinema;
    sample.plain=cockpit.plain;
    sample.riding=riding && !sample.cinema;
    // Use the native camera for the entire cut. Keep the cockpit preference.
    sample.filterBob=filterBob && !sample.cinema && !sample.plain;
    if(sample.recenter){
        const Levers held=cockpit.levers;
        cockpit.clearInput(armedPad);
        cockpit.levers.relay(held);     // a pilot who recentres in flight flies on
        auto anchor=Seat{}.locate(begun,{},sample.eyes,aspect);
        if(!anchor){inhibitReset();finish();return {};}
        menuPose=anchor->panel;     // how the cabin leans stays as it was seen: a recentre does not change it
        LOGI("XR reset origin and fixed panel at %lld",begun);
    }
    // Commit only after a valid stereo pose. A suppressed frame consumes
    // the edge without changing the next visible pair.
    // During PLT02-only startup there is no standalone glove to fall back to.
    if(bodyRequested && !(cockpit.starting() && cockpit.showPilot && !cockpit.hasGloves())){
        cockpit.showPilot=!cockpit.showPilot;
        LOGI("Cockpit pilot body=%d",cockpit.showPilot);
    }
    if(sample.recenter) lookUp.cancel();
    recenter=false;
    // The seat lever acts before the camera, so the view, the seat and the
    // hands of one frame share one shift. A recentre keeps it: the head
    // returns to the saved home position.
    const auto elsewhere=[&](int i){
        // On a stick, on PITCH LOCK, or about to take that because it is the nearer one. A hand that has the lever of the seat keeps it.
        // The slab of a side deck may stand over the lever of the seat: a hand on the slab does not take that through it.
        const auto at=stands(cockpit.seat.position);
        return cockpit.levers.side[i].latched ||
               cockpit.seat.owner!=i && (cockpit.leverHas(hands[i],i,at) || cockpit.decks.covers(hands[i].inSeat(at.seen)));
    };
    // VOL is turned by a finger and not gripped, but for seconds: whoever has it does not fire, however hard the hand is closed.
    const auto turns=[&](int i){return cockpit.voice.adjusting() && cockpit.voice.digit()%2==i;};
    const auto asSeen=stands(cockpit.home);
    const auto at=[&](int i){return cockpit.detach.reaches(i,hands[i],atGrip(i),asSeen) || turns(i);};
    const bool busyHand[2]{elsewhere(0),elsewhere(1)},atGrips[2]{at(0),at(1)};
    cockpit.detach.feel(hands,atGrips,detachShift,asSeen,cockpit.decks.off,!menuPlay() && !cockpit.handsRest,
                        detachLive && !traceMask(),begun);      // detachLive is of the last pair of pictures, and a flat menu has none
    const HandInput grasping[2]{cockpit.detach.taking(hands[0],0),cockpit.detach.taking(hands[1],1)};
    cockpit.seat.update(grasping,Stands{Pair::leaned(menuPose,menuTilt),menuPose},cockpit.seatLever(),busyHand,begun);
    // Taken and let go at once it asks for the recentre. That comes with the next frame, as every other.
    if(cockpit.seat.tapped()){lookUp.ask(begun);LOGI("Seat lever let go at once: recentre when the head is up and still");}
    if(!cockpit.seatLever()) lookUp.cancel();
    if(lookUp.waits()){
        const auto& e=sample.eyes;
        const Vec look=plus(rotate(e[0].pose.orientation,{0,0,-1}),rotate(e[1].pose.orientation,{0,0,-1}));
        recenter=lookUp.step(begun,scale(plus(e[0].pose.position,e[1].pose.position),.5f),scale(look,1/std::sqrt(dot(look,look))));
    }
    keepSeat();
    logCabin();
    if(!sample.cinema && !sample.plain) sample.home=cockpit.seat.position;
    return sample;
}
bool Display::copy(const ervr::Dx12Frame& f,const Pair& pair,int eye,const HudTransfer* transfer){
    if(lost || !pair.sampledTogether(begun) || eye<0 || eye>1) return false;
    // The replay replaces the left image in the same buffer. Reject a right
    // copy before the left or after a buffer/extent change, before acquiring.
    if(eye==0){
        if(copiedEyes || !f.backBuffer || !f.width || !f.height) return false;
    }else if(copiedEyes!=1 || f.backBuffer!=leftSource.backBuffer ||
             f.width!=leftSource.width || f.height!=leftSource.height ||
             f.format!=leftSource.format || f.device!=leftSource.device) return false;
    // A flat-HUD extraction and a separately supplied atlas are exclusive.
    // Never ignore an extraction request after scheduling unmasked markers.
    if(transfer && (copiedEyes || markerTime)) return false;
    if(!copiedEyes && cockpit.ready()){
        bool deck=armedPad || viewmode::desktop() || followed; // for those two the pad is the game's own: pad() adds nothing
#if defined(AC6VR_FITTING) || defined(AC6VR_SIMULATED_XR)
        deck|=fitting;
#endif
#if !defined(AC6VR_FITTING) && !defined(AC6VR_SIMULATED_XR)
        if(rosterTime!=begun){
            auto squad=voiceExchange().frame(begun);
            if(squad || voiceRoom) updateVoiceSquad(squad);
        }
        const auto damageFrame=cabinDamage.present(pair.time,
            voiceFocus && !cockpit.plain && !cockpit.cinema && !cockpit.starting() && !cockpit.damage,
            voiceRoom?voiceRoom->session:0);
        // Down is down, also behind the menu of the headset, where the effects rest.
        // And in the game's own view: the pilot who comes back to the cabin finds the shutdown where it is by then.
        cockpit.liveDamage=voiceRoom && voiceDown?2u:damageFrame.lamps;
        cockpit.alone=cockpit.reboot.lost || (!voiceRoom && !cockpit.reboot.active);
        cockpit.radioGone=hurt.ahead(CabinVoice::clock());
        cockpit.glitch=MonitorGlitch::at(damageFrame.glitch.level,pair.time,damageFrame.glitch.since,
                                         damageFrame.glitch.seed,cockpit.monitorSettings.gain);
        // Confirmed shutdown also inhibits the deck when visual effects
        // are suspended. Heavy damage and a low AP warning alone do not.
        cockpit.inputPaused=!cockpit.plain && (damageFrame.inhibit || (voiceRoom && voiceDown));
        if(cockpit.inputPaused) deck=false;
#endif
        cockpit.useTrace(deck && cockpit.damageState()!=2 ? traceInput : armtrace::Session{},pair.time);
        traceInput={};
        // Not for the hands that only follow a gamepad, on the monitor or in the headset: that one is as it is.
        detachAsked=viewchoice::get(viewchoice::StickDetach)==1;
        if(const bool may=!viewmode::desktop() && !followed;may!=detachMay){detachMay=may;cockpit.detach.begin(may && detachAsked);}
        cockpit.detach.want=detachMay && detachAsked;
        // Nor is there a choice for those hands: they lean as far as the pad says.
        for(int i=0;i<2;++i) cockpit.levers.side[i].stage=leverfeel::stage(i,detachMay?viewchoice::stageOf(viewchoice::get(i?viewchoice::SenseRight:viewchoice::SenseLeft)):-1);
        cockpit.systemMay=handsHeard && controllersLive() && !followed && !viewmode::desktop();
        cockpit.track(hands,pair,deck);
        if(cockpit.reboot.obeys) cockpit.ignition.pausePulse=false;
        if(cockpit.ignition.pausePulse){
            menuAskedAt=GetTickCount64();
            if(windowWaits()){showWindow();cockpit.ignition.pausePulse=false;}      // the next press closes it
            else if(cockpit.outOfAction()) systemAt=pair.time;
        }
        for(int i=0;i<2;++i) if(const auto& s=cockpit.detach.side[i];(s.came || s.went) && detachLines<300){
            ++detachLines;
            LOGI("Lever %s: hand=%d, asked for=%d",s.came?"off its mount":"back on its mount",i,cockpit.detach.want);
        }
        if(cockpit.sayDetach(noticeJapanese)) tell(options::told(options::StickDetach,0,noticeJapanese));
        if(cockpit.adjusting()!=decksSaid){
            decksSaid=!decksSaid;
            cockpit.sayDecks(noticeJapanese);
            LOGI("LEVER POSITION SETTING=%d left=%.4f right=%.4f",decksSaid,cockpit.decks.off[0],cockpit.decks.off[1]);
        }
        handsKept={pair.time,pair.anchor(),pair.eye[0].view.pose,deck,cockpit.levers.toggle};
        handsKept.home=pair.home;handsKept.tilt=pair.tilt;
        for(int i=0;i<2;++i){
            const auto& stick=cockpit.levers.side[i];
            handsKept.hands[i]=hands[i];
            handsKept.held[i]=stick.latched || cockpit.detach.out(i);
            [](auto& kept){if constexpr(requires{kept.feel;}) kept.feel=fingerfeel::chosen;}(handsKept);
            handsKept.axis[i]=stick.axis;
            handsKept.tip[i]=cockpit.drawnFinger(i);
            const auto& c=cockpit.feel.click[i];
            handsKept.presses[i]=c.serial;
            handsKept.pressed[i]={c.x,c.y,c.z};
        }
        // What the centre display of the cabin says of a restart. The starter there is the A button here, or the lower part of the right pad.
        if(cockpit.plain) rebootLine(pair.time,restartOnPad?noticeJapanese?L"   右の板の下：再起動":L"   RIGHT PAD DOWN: REBOOT":noticeJapanese?L"   A：再起動":L"   A: REBOOT");
        // The ring is mostly hidden: a light tick within reach, a firm one
        // when it is held.
        if(cockpit.eject.grabbed>=0) tick(cockpit.eject.grabbed,.8f,60'000'000);
        else if(cockpit.eject.entered>=0) tick(cockpit.eject.entered,.35f,30'000'000);
        // Everything else that a finger works: once, faintly, when it changes.
        for(int i=0;i<2;++i) if(const auto t=cockpit.feel.out[i];t.ms){
            tick(i,t.strength*fingerfeel::now().strength,XrDuration(float(t.ms)*fingerfeel::now().length*1e6f));
            if(feltLines<300){++feltLines;LOGI("Felt hand=%d strength=%.2f picture in %.1f ms, the last one waited %.2f ms too long",i,t.strength,
                picture::seen?double(picture::seen-picture::clock())/1e6:0.,double(pulses.behind())/1e6);}
        }else if(const auto up=cockpit.feel.soft[i];up.ms) tick(i,up.strength,XrDuration(up.ms)*1'000'000);
        const bool isolated=cockpit.traceBoundary || cockpit.ignition.pausePulse ||
                            cockpit.aux.pulse>=AuxSwitches::LeftArm;
        for(int i=0;i<2;++i) if(cockpit.detach.side[i].came || cockpit.detach.side[i].went) for(int k=0;k<2;++k) handGate[k].buttonsRest(k==i);
        for(int i=0;i<2;++i){
            const auto& s=cockpit.detach.side[i];
            if(cockpit.detach.turned(i) || s.came || s.went || (s.out && cockpit.adjusting())) handGate[i].stickRests();
            // With its stick on the glove a hand has its buttons and its weapons, and flies by its thumb, also under ARM TRACE: pad() keeps the weapons still there.
            handGate[i].filter(buttons[i],hands[i],deck && !menuPlay() && (cockpit.levers.side[i].latched || s.out) && !cockpit.starting() && !cockpit.handsRest,
                               traceMask()!=0 && !s.out,isolated,chooser.quiet(),s.out && cockpit.detach.flies(i));
        }
        if(cockpit.detach.any()){
            Buttons flown[2]{buttons[0],buttons[1]},keys[2]{buttons[0],buttons[1]};
            chooser.mask(flown,true);
            chooser.mask(keys,false);
            for(int i=0;i<2;++i)
                if(cockpit.detach.out(i)) buttons[i]=cockpit.detach.flies(i)?flown[i]:keys[i];
                else buttons[i]=traceMask()?flown[i]:keys[i];
        }else chooser.mask(buttons,traceMask()!=0);
        detachLive=deck && !menuPlay() && !cockpit.starting() && !cockpit.handsRest && !cockpit.adjusting() && !traceMask() && !isolated && !chooser.quiet() && cockpit.damageState()!=2;
        for(int i=0;i<2;++i){
            const bool fires=cockpit.detach.side[i].grip.fires;
            if(fires && !std::exchange(detachShot[i],fires) && detachLines<300){++detachLines;LOGI("Shoulder weapon by GRIP: hand=%d force=%.2f",i,hands[i].pressure);}
            detachShot[i]=fires;
        }
        repair.step((handsPad(AuxSwitches::None).wButtons&XINPUT_GAMEPAD_DPAD_UP)!=0,
                    [](const auto& aux){if constexpr(requires{aux.repair();}) return bool(aux.repair());else return false;}(cockpit.aux),pair.time);
        traceTime=pair.time;
        if(transfer && hudEnabled()){
            const auto& h=transfer->capture;
            if(h.valid && h.tex && h.width==f.width && h.height==f.height &&
               target[2].extent.width==int(h.width) && target[2].extent.height==int(h.height) &&
               transfer->source==MarkerHud{begun,h.tex,h.width,h.height,true} &&
               transfer->atlas!=h.texOverWhite && transfer->atlas!=f.backBuffer &&
               transfer->atlas!=instrumentSource){
                markers.build(pair,transfer->targets,transfer->sight);
                if(cockpit.setHudMarkers(markers,transfer->atlas,transfer->source,transfer->ink,transfer->upload))
                    transferHud=h;
            }
        }
        if(markerTime==pair.time && markerAtlas && !cockpit.cinema && !cockpit.starting() && cockpit.damageState()!=2)
            cockpit.setMarkers(pair.time,markers,markerAtlas.Get());
#if !defined(AC6VR_FITTING) && !defined(AC6VR_SIMULATED_XR)
        // The clock of a shutdown is the one of the cabin, which has just taken this pair: its lamps go by it, too.
        const bool down=!cockpit.plain && (voiceRoom?voiceDown:(damageFrame.down || cockpit.damage==2));
        const auto place=cockpit.plain?std::optional<VoicePlace>{VoicePlace{}}:VoicePlace::of(pair);
        speakersAt=place.value_or(speakersAt);
        hurt.drawn(cockpitVoice(cockpit.voice,voicePower,pair.time,place,true,down,cockpit.plain?CabinDamage::Output{}:damageFrame,
                                stopOf(cockpit.emergency),cockpit.cinema),CabinVoice::clock());
#endif
    }
    unsigned bit=1u<<eye;
    beyond.reset();
    if((cockpit.plain || cockpit.cinema) && !viewmode::desktop() && !viewmode::dark() && hudPicture.valid && hudPicture.texOverWhite){
        const auto board=hudBoard(pair);
        beyond=viewsurround::board(pair.eye[eye].view,board.pose,board.size);
    }
    if(!eye){
        glazed=glassLive() && glass.prepare(f.device,format);
        if(glazed) followAim(pair);
    }
    cockpit.onDisplay={};
    if(glazed){
        const auto& h=hudPicture;
        const auto& e=target[eye].extent;
        glass.aim(pair,pair.eye[eye],hudBoard(pair),{h.tex,h.texOverWhite,h.format,h.width,h.height,ervr::Dx12Blitter::StorageIsGammaEncoded(h.format)},
                  e.width,e.height,splitLive() && h.format==DXGI_FORMAT_R8G8B8A8_UNORM && HudStage::of(h.width,h.height).height>=720,ring);
        cockpit.onDisplay={&glass,&hudglass::Glass::call};
    }
    if(!eye) smoother.pair(pair);
    const bool copied=blitImage(f,eye,&pair.eye[eye]);
    cockpit.onDisplay={};
    if(!copied){
        if(eye==1) ++rightBlitFailures;
        return false;
    }
    if(!eye) leftSource=f;
    if(viewmode::desktop()) windowAim=pair.gameBase.forward;
    copiedEyes|=viewmode::desktop()?3u:bit; // the one eye is all
    if(!loggedOptics){
        auto& w=pair.eye[eye].warp;
        auto at=[&](int k,float x,float y){return w[k]+x*w[4+k]+y*w[8+k];};
        auto pixel=[&](int k,float x,float y){return at(k,x,y)/at(2,x,y);};
        float spanX=f.width*(pixel(0,1,.5f)-pixel(0,0,.5f));
        float spanY=f.height*(pixel(1,.5f,1)-pixel(1,.5f,0));
        LOGI("XR eye %d source=%ux%u centre spans=%.1fx%.1f px tan=(%.3f %.3f)",eye,f.width,f.height,spanX,spanY,pair.tanX,pair.tanY);
        loggedOptics=copiedEyes==3;
    }
    return true;
}
// Once for a pair, before its first eye.
void Display::followAim(const Pair& pair){
    const auto aim=aimed.step(pair.time,hudaim::seen(pair),scene::piloted.load(std::memory_order_relaxed));
    ring=hudaim::place(aim,pair.home);
    ringWatch.add(aim,ring);
    if(std::abs(pair.time-ringTold)<10000000000ll) return;
    ringTold=pair.time;
    const auto w=std::exchange(ringWatch,{});
    if(ringLines++<400) LOGI("Aim circle: aim side %+.1f to %+.1f, up %+.1f to %+.1f deg; behind the instruments in %u of %u pictures; now side %+.1f up %+.1f",
        w.left/hudaim::kDegree,w.right/hudaim::kDegree,w.down/hudaim::kDegree,w.up/hudaim::kDegree,w.held,w.frames,ring.at.side/hudaim::kDegree,ring.at.up/hudaim::kDegree);
}
// Where the HUD hangs: in the cabin 50 metres ahead (hud_glass.hpp), as large as two metres ahead, where a page of the game
// is, over the instruments, and that of a scene; in the game's own view on the game's own picture.
Display::HudBoard Display::hudBoard(const Pair& pair) const {
    const auto& e=target[2].extent;
    const float ratio=e.width>0?float(e.height)/e.width:1.f;
    if(!cockpit.plain || cockpit.cinema){
        const XrPosef hangs=pair.board();
        const HudBoard near_{panelAt(hangs),{uiWidth,uiWidth*ratio}};
        if(cockpit.cinema || !cockpit.ready() || viewmode::desktop()) return near_;
        return glazed?hudglass::away(hangs,near_):pageOpen()?hudglass::raised(hangs,near_):near_;
    }
    const auto screen=viewscreen::place(pair,screenAt,1/ratio);
    return {screen.pose,{screen.width,screen.width*ratio}};
}
std::optional<Display::Shown> Display::shown(const Pair& pair,int eye) const {
    const auto image=[](const Chain& c){return c.held && c.index<c.images.size()?c.images[c.index].texture:nullptr;};
    if(lost || eye<0 || eye>1 || (copiedEyes&3)!=3 || !pair.sampledTogether(begun) || (transferHud.valid && !(copiedEyes&4))) return {};
    const auto board=hudBoard(pair);
    Shown out{image(target[eye]),hudStands()?image(target[2]):nullptr,board.pose,board.size,format,cockpit.depthSeen(eye,pair.time)};
    if(!out.eye) return {};
    return out;
}
bool Display::copyHud(const ervr::Dx12Frame& f,const ervr::HudFrame& hud){
    if(!hudEnabled() || !begun || copiedEyes!=3 || !hud.valid || !hud.tex ||
       hud.width!=f.width || hud.height!=f.height) return false;
    if(transferHud.valid && (hud.tex!=transferHud.tex || hud.texOverWhite!=transferHud.texOverWhite ||
       hud.format!=transferHud.format || hud.width!=transferHud.width || hud.height!=transferHud.height))
        return false;
    if(!glazed && !blitImage(f,2,nullptr,&hud)) return false;   // else it is in the eyes already
    copiedEyes|=4;
    return true;
}
void Display::Smoother::pair(const Pair& p){
    const auto now=GetTickCount64();
    const int quality=quality::current.load(std::memory_order_acquire);
    in=smaa::now(now,quality) && pass.ready();
    const int part=int(std::lround(narrow::left(p)*narrow::kSteps));
    const auto v=narrow::wanted.load(std::memory_order_relaxed);
    columns=v.columns && v.part==part?v.columns:part;      // as many as the game has drawn, before it stretched them over its width
    if(in!=told){
        told=in;
        toldAt=now;
        if(lines++<400) LOGI("SMAA: %s at %llu ms, quality set %d, %d/80 columns",in?"in":"out",static_cast<unsigned long long>(now),quality,columns);
        (void)pass.cost(0);(void)pass.cost(1);
    } else if(in && now-toldAt>=5000){
        toldAt=now;
        const double l=pass.cost(0),r=pass.cost(1);
        if(lines++<400) LOGI("SMAA: GPU %.3f ms left, %.3f ms right, quality set %d, %d/80 columns",l,r,quality,columns);
    }
}
bool Display::blitImage(const ervr::Dx12Frame& f,int eye,const Eye* optical,const ervr::HudFrame* hud,
                        const GaragePass* garage){
    Chain& c=target[eye];
    if(c.held || f.queue!=queue) return false;
#ifndef AC6VR_SIMULATED_XR
    if(pump && !pump->retire()){if(!pump->busy()) lose(relink::End::lost);return false;}
#endif
    uint32_t& index=c.index;
    if(!std::exchange(c.kept,false) && !viewmode::desktop()){
        XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        XR_TRY(xrAcquireSwapchainImage(c.handle,&ai,&index));
        XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
        // A compositor that died must not take the game along. One that is only busy answers within a refresh.
        wi.timeout=3'000'000'000;
        const auto waited=xrWaitSwapchainImage(c.handle,&wi);
        XR_TRY(waited);
        if(waited==XR_TIMEOUT_EXPIRED){
            LOGE("OpenXR xrWaitSwapchainImage: no image in 3 s");
            lose(relink::End::lost);
            return false;
        }
    }
    c.held=true;
    ervr::BlitParams bp;
    // Blitter invokes overlay synchronously, after alpha recovery, before SubmitList.
    struct PostHud {
        Display* display;
        ID3D12Resource* quad;
        decltype(bp.overlay) previous;
        void* context;
        bool masked{};
    } post{};
    if(optical){
        bp.eyeWarp=optical->warp.data();
        bp.sharpen=sharpen;
        if(smoother.in){
            smoother.at=optical;
            smoother.eye=eye;
            bp.beforeContext=&smoother;
            bp.before=[](void* ctx,ID3D12Device* d,ID3D12CommandQueue* q,ID3D12GraphicsCommandList* l,ID3D12Resource* picture,int slot)->ervr::BlitParams::Instead {
                auto& s=*static_cast<Smoother*>(ctx);
                s.last=s.pass.record(d,q,l,picture,slot,s.eye,s.columns,s.at->warp.data());
                if(!s.last.picture) return {};
                return {s.last.picture,s.last.format,s.last.warp.data()};
            };
        }
        bp.rates=unseen::rates.own(eye);
        // The eye's own swapchain image: the emergency camera copies the
        // world from it before the monitor pass hides the game picture.
        // A runtime may hand back an index outside the enumerated images.
        cockpit.bind(bp,*optical,instrumentSource,eye,index<c.images.size()?c.images[index].texture:nullptr);
        // No mask or missing exposure pipeline: discard the whole projection.
        // finish() releases the held image even for an incomplete pair.
        if(cockpit.cinema && !bp.overlay) return false;
    }
    bp.dstFormat=format;
    bp.linearizeSrc=ervr::Dx12Blitter::StorageIsGammaEncoded(f.format);
    if(optical && beyond)
        surround.bind(bp,f.device,format,c.extent.width,c.extent.height,*beyond,
                      {hudPicture.tex,hudPicture.texOverWhite,hudPicture.format,hudPicture.width,hudPicture.height,
                       ervr::Dx12Blitter::StorageIsGammaEncoded(hudPicture.format)},
                      cockpit.cinema && cockpit.frameMask?&cockpit.frameMask->eye[eye]:nullptr);
    if(garage && !optical && !hud && !copiedEyes && eye==2 && hasHud && !transferHud.valid)
        garageLayer.bind(bp,f.device,f.backBuffer,c.extent.width,c.extent.height,begun,*garage);
    if(hud){
        if(splitLive() && !cockpit.covered && cockpit.hasInstruments(hud->tex) && instrumentSource==hud->tex &&
           (viewmode::desktop() || HudStage::of(hud->width,hud->height).height>=720)){
            panelMask.prepare(c.extent.width,c.extent.height);
            panelMask.bind(bp);
        }
        if(transferHud.valid && index<c.images.size()){
            post={this,c.images[index].texture,bp.overlay,bp.context};
            bp.context=&post;
            bp.overlay=[](void* ctx,ID3D12GraphicsCommandList* list,D3D12_CPU_DESCRIPTOR_HANDLE rtv,int slot){
                auto& p=*static_cast<PostHud*>(ctx);
                if(p.previous) p.previous(p.context,list,rtv,slot);
                auto& d=*p.display;
                auto& h=d.transferHud;
                p.masked=d.cockpit.suppressHudMarkers(list,p.quad,rtv,{d.begun,h.tex,h.width,h.height,true});
            };
        }
        bp.linearizeSrc=ervr::Dx12Blitter::StorageIsGammaEncoded(hud->format);
        bp.srcIsShaderResource=true;
        bp.src2=hud->texOverWhite;
        bp.alphaMode=bp.src2?ervr::BlitParams::Alpha::Dual:ervr::BlitParams::Alpha::Max;
    }
    // On the panel of the cabin and on the flat screen alike: what can be pressed is also seen.
    if(!optical){
        skipLayer.bind(bp,f.device,c.extent.width,c.extent.height,skipShown,noticeJapanese);
        if(hud && cockpit.plain && !cockpit.cinema) noticeLayer.bind(bp,f.device,c.extent.width,c.extent.height,noticeText);
        if(!hud) micLayer.bind(bp,f.device,c.extent.width,c.extent.height,micFace);
        pauseLayer.bind(bp,f.device,c.extent.width,c.extent.height,pauseFace,reportFace);      // last: over all the others
    }
    const bool done=index<c.images.size() &&
        blit.Copy(f.queue,hud?hud->tex:f.backBuffer,hud?D3D12_RESOURCE_STATE_RENDER_TARGET:D3D12_RESOURCE_STATE_PRESENT,
                  c.images[index].texture,D3D12_RESOURCE_STATE_RENDER_TARGET,bp) &&
        (!post.display || post.masked);
    if(!done && optical) cockpit.resend();
    if(done && imageSink.call)
        imageSink.call(imageSink.context,f.queue,c.images[index].texture,optical?eye:hud?2:3,begun);
    return done;
}
// All writes and transitions back to RENDER_TARGET are submitted on the
// session's direct queue before any image is released (XR_KHR_D3D12_enable).
// Keep the CPU fence for partial sets, menus and the compatibility option.
bool Display::releaseImages(bool completePair,const XrFrameEndInfo& end){
    if(viewmode::desktop()){
        for(auto& c:target) c.held=false;
        return !lost;
    }
#ifndef AC6VR_SIMULATED_XR
    // What this refresh does not show stays ours, so that the picture before it can be shown again (xr_layers.hpp).
    Layers next;
    next.take(end);
    for(auto& c:target) if(c.held && !next.uses(c.handle)){
        if(c.index<c.images.size()){c.kept=true;c.held=false;}
        else picture.forget();      // an image of nobody goes back, and with it what the chain showed
    }
#endif
    if(!target[0].held && !target[1].held && !target[2].held) return true;
#ifndef AC6VR_SIMULATED_XR
    if(pump && pump->paced()){
        // The pump gives them back once the GPU has finished them.
        for(auto& c:target) if(c.held){lent[lending++]=c.handle;c.held=false;}
        return !lost;
    }
#endif
    if(!completePair || waitOnCpu || (target[2].held && !(copiedEyes&4))){
        ++ticket;
        // A GPU held up for seconds and then going on must not cost the rest of the session (gpu_wait.hpp).
        const auto wait=SUCCEEDED(queue->Signal(ready,ticket))?gpuWait(ready,ticket,completedEvent):GpuWait{};
        if(wait.ms>=1000) LOGW("XR GPU held up for %u ms at %llu",wait.ms,ticket);
        if(!wait.done){
            LOGE("XR GPU fence failed at %llu; suspending output",ticket);
            lose(relink::End::lost);
            return false;
        }
    }
#ifndef AC6VR_SIMULATED_XR
    // The pump is resting and its queue is the session's: that one goes on when the game's has drawn the images.
    if(pump && !pump->follow(queue)){lose(relink::End::lost);return false;}
#endif
    for(auto& c:target) if(c.held){
        XrSwapchainImageReleaseInfo ri{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        ok(xrReleaseSwapchainImage(c.handle,&ri),"xrReleaseSwapchainImage");
        c.held=false;
    }
    return !lost;
}
XrResult Display::endFrame(const XrFrameEndInfo& end){
    if(viewmode::desktop()) return XR_SUCCESS;
#ifndef AC6VR_SIMULATED_XR
    if(pump && pump->paced()){
        const auto n=std::exchange(lending,0u);
        const auto handed=pump->submit(end,queue,{lent.data(),n});
        if(handed!=XR_TIMEOUT_EXPIRED) return handed;
        // The runtime holds the pump: the images stay ours, the next pair is drawn into them.
        for(unsigned i=0;i<n;++i) for(auto& c:target) if(c.handle==lent[i]) c.kept=true;
        return XR_SUCCESS;
    }
    if(pump) pump->remember(end);
    return picture.end(session,end,!lost);
#else
    return xrEndFrame(session,&end);
#endif
}
bool Display::finish(const Pair* completed,const ervr::Dx12Frame* menu,const GaragePass* garage){
    if(!begun) return false;
#if !defined(AC6VR_FITTING) && !defined(AC6VR_SIMULATED_XR)
    // The monitor has the game's own picture of a mission, its normal view or a cutscene: nothing is drawn here.
    if(windowTalk && viewmode::desktop() && !copiedEyes){
        if(rosterTime!=begun){
            auto squad=voiceExchange().frame(begun);
            if(squad || voiceRoom) updateVoiceSquad(squad);
        }
        hurt.rest();
    }
#endif
    XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};
    end.displayTime=begun-shift;
    end.environmentBlendMode=XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    XrCompositionLayerProjectionView views[2]{};
    XrCompositionLayerProjection projection{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    XrCompositionLayerQuad panel{XR_TYPE_COMPOSITION_LAYER_QUAD};
    const XrCompositionLayerBaseHeader* layers[2]{};
    end.layers=layers;
    bool both=completed && completed->sampledTogether(begun) && (copiedEyes&3)==3 && !lost;
    // Once stereo commands have been submitted they cannot be rolled back.
    // Discard an incomplete transfer rather than presenting a duplicate or one eye.
    if(transferHud.valid && !(copiedEyes&4)){
        if((copiedEyes&3)==3) ++missingHud;
        both=false;
    }
    if(both){
        menuPose=completed->panel;
        menuTilt=completed->tilt;
        for(int i=0;i<2;++i){
            auto& v=views[i];
            v.type=XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
            v.pose=completed->eye[i].view.pose;
            v.fov=completed->eye[i].view.fov;
            v.subImage.swapchain=target[i].handle;
            v.subImage.imageRect.extent=target[i].extent;
        }
        projection.space=space;
        projection.viewCount=2;
        projection.views=views;
        layers[end.layerCount++]=reinterpret_cast<const XrCompositionLayerBaseHeader*>(&projection);
    }
    bool hud=both && hudStands();
    // A flat menu can reuse the native HUD chain. It never shares a frame
    // with the stereo HUD, and needs no alpha reconstruction.
    int uiChain=hasHud?2:0;
    if(hud || (!completed && !copiedEyes && menu && !lost && !viewmode::desktop() && blitImage(*menu,uiChain,nullptr,nullptr,garage))){
        auto& chain=target[uiChain];
        if(hud) panel.layerFlags=XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
        panel.space=space;
        panel.eyeVisibility=XR_EYE_VISIBILITY_BOTH;
        panel.subImage.swapchain=chain.handle;
        panel.subImage.imageRect.extent=chain.extent;
        panel.pose=panelAt(menuPose);
        float ratio=hud?float(chain.extent.height)/chain.extent.width:float(menu->height)/menu->width;
        panel.size={uiWidth,uiWidth*ratio};
        if(hud){
            const auto screen=hudBoard(*completed);
            panel.pose=screen.pose;
            panel.size=screen.size;
            if(cockpit.plain && !cockpit.cinema && std::abs(completed->gameFov-toldFov)>.02f && fovLines<200){
                toldFov=completed->gameFov;
                ++fovLines;
                LOGI("Normal view: the game's field of view %.1f deg, its HUD %.1f m wide at %.0f m",toldFov*57.29578f,screen.size.width,screenAt);
            }
        }
        layers[end.layerCount++]=reinterpret_cast<const XrCompositionLayerBaseHeader*>(&panel);
    }
    if(!releaseImages(both,end)){end.layerCount=0;both=false;}
    markerTime=0;
    noticeText.clear();
    markerAtlas.Reset();
    transferHud={};
    leftSource={};
    const XrTime shown=std::exchange(begun,0);
    const bool inEyes=std::exchange(glazed,false);
    if(!ok(endFrame(end),"xrEndFrame")) return false;
    if(both){++projected;if(hud || (inEyes && (copiedEyes&4))) ++hudFrames;}
    else if(end.layerCount) ++flat;
    else if((copiedEyes&3)==1){
        ++partial;
        static unsigned lines=0;
        if(lines++<200) LOGW("Incomplete eye pair at %lld: right blit failures in this window=%u",shown,rightBlitFailures);
    }
    // Include the 300th result in the same window as its prediction.
    if(++sampled==300){
        const unsigned empty=sampled-projected-flat;
        LOGI("XR last 300 waits: period=%.3fms longer intervals=%u discarded=%u tracking gaps=%u stereo=%u hud=%u menu=%u "
             "empty=%u leftOnly=%u rightBlitFailures=%u missingTransferHud=%u noRender=%u longest=%.3fms",
             displayPeriod*1e-6,late,discarded,gaps,projected,hudFrames,flat,
             empty,partial,rightBlitFailures,missingHud,suppressed,longestInterval*1e-6);
#ifdef AC6VR_SIMULATED_XR
        lastTotals={projected,flat,empty,partial,suppressed,late,gaps,missingHud,rightBlitFailures,longestInterval};
#endif
        sampled=late=discarded=gaps=projected=hudFrames=flat=0;
        partial=rightBlitFailures=missingHud=suppressed=0;
        longestInterval=0;
        if(const auto t=frameclock::state.told();t.stale || t.moved)
            LOGW("XR display time not forward in the last 300 waits: %u frames ended without a picture of their own, the clock "
                 "moved %u times, farthest back %.3fms",t.stale,t.moved,t.back*1e-6);
    }
    if(both) pairedAt=shown;
    // A flat screen handed over is no gap: there the levers are let go at once.
    paired=both || (paired && !menu && !lost && shown>=pairedAt && shown-pairedAt<pairGrace);
    splitHeld=both || (splitHeld && !menu && !lost);
    if(!paired){
        const Levers held=cockpit.levers;
        cockpit.clearInput();
        if(!menu && !lost) cockpit.levers.keep(held);   // the headset was lost for longer: the hands still hold what they held
        for(auto& g:handGate){Buttons none{};g.filter(none,{},false,false);}    // but what they press has to be pressed anew
        armedPad=false;
    }
#if !defined(AC6VR_FITTING) && !defined(AC6VR_SIMULATED_XR)
    if(!both) clearDamage();
#endif
    return both;
}
Display::~Display(){
#if !defined(AC6VR_FITTING) && !defined(AC6VR_SIMULATED_XR)
    windowTalk=false;
    detachDischarge();
#endif
    if(begun) finish();
    drop(true);
    blit.Release();
    if(ready) ready->Release();
    if(completedEvent) CloseHandle(completedEvent);
}
} // namespace ac6
