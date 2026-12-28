// Minimal scripted OpenXR runtime linked only into blit_test, using WARP
// textures for real copies. Never touches the registered system XR runtime.
#include "lean_hand.hpp"
#include "lock_transfer.hpp"
#include <wrl/client.h>
#include <iostream>

namespace {
ID3D12Device* device;
struct Chain {
    Microsoft::WRL::ComPtr<ID3D12Resource> image;
    int state=0;
} eyes[3];
Chain& chain(XrSwapchain h){return *reinterpret_cast<Chain*>(h);}
XrSessionState eventState=XR_SESSION_STATE_READY;
bool running=false,render=true,tracked=true,frame=false,discard=false;
int allocated=0,panels=0,projections=0,empty=0,freed=0,huds=0;   // huds: with the HUD as a layer over the eyes
XrTime predicted=0;
XrDuration framePeriod=1;
int periodsElapsed=1;
unsigned waited=0;
bool badRightImage=false,badHudImage=false;
XrTime pending=0;
float stickY=0,headX=0,headZ=0,anchorX=0,headYaw=0,anchorYaw=0;
bool xrFocused=true,releasePrimary=false;
bool movedUi=false;
unsigned handStep=0;
XrAction forceAction{},triggerAction{},primaryAction{},padAction{};
XrSpace local=reinterpret_cast<XrSpace>(1),head=reinterpret_cast<XrSpace>(2);
#define CHECK(x) do{if(!(x)){std::cerr<<"mock XR violation "<<__LINE__<<" "<<#x<<"\n"; std::exit(2);}}while(false)
XrResult XRAPI_CALL requirements(XrInstance,XrSystemId,XrGraphicsRequirementsD3D12KHR* p){
    p->adapterLuid=device->GetAdapterLuid();
    p->minFeatureLevel=D3D_FEATURE_LEVEL_11_0;
    return XR_SUCCESS;
}
}
extern "C" {
#define API(name) XrResult XRAPI_CALL name
API(xrCreateInstance)(const XrInstanceCreateInfo*,XrInstance* p){
    *p=reinterpret_cast<XrInstance>(1);return XR_SUCCESS;
}
API(xrGetInstanceProcAddr)(XrInstance,const char* name,PFN_xrVoidFunction* p){
    CHECK(!strcmp(name,"xrGetD3D12GraphicsRequirementsKHR"));
    *p=reinterpret_cast<PFN_xrVoidFunction>(requirements);return XR_SUCCESS;
}
API(xrGetSystem)(XrInstance,const XrSystemGetInfo*,XrSystemId* p){*p=1;return XR_SUCCESS;}
API(xrCreateSession)(XrInstance,const XrSessionCreateInfo* info,XrSession* p){
    CHECK(static_cast<const XrGraphicsBindingD3D12KHR*>(info->next)->device==device);
    *p=reinterpret_cast<XrSession>(1);return XR_SUCCESS;
}
API(xrCreateReferenceSpace)(XrSession,const XrReferenceSpaceCreateInfo* info,XrSpace* p){
    *p=info->referenceSpaceType==XR_REFERENCE_SPACE_TYPE_LOCAL?local:head;return XR_SUCCESS;
}
API(xrCreateActionSet)(XrInstance,const XrActionSetCreateInfo*,XrActionSet* set){
    *set=reinterpret_cast<XrActionSet>(1);return XR_SUCCESS;
}
API(xrCreateAction)(XrActionSet,const XrActionCreateInfo* info,XrAction* a){
    CHECK(info->actionType==XR_ACTION_TYPE_VECTOR2F_INPUT || info->countSubactionPaths==2);
    static uintptr_t next=0;
    *a=reinterpret_cast<XrAction>(++next);
    if(!strcmp(info->actionName,"pressure_force")) forceAction=*a;
    if(!strcmp(info->actionName,"primary")) primaryAction=*a;
    if(!strcmp(info->actionName,"trigger")) triggerAction=*a;
    if(!strcmp(info->actionName,"pad")) padAction=*a;
    return XR_SUCCESS;
}
API(xrCreateActionSpace)(XrSession,const XrActionSpaceCreateInfo* info,XrSpace* p){
    CHECK(info->poseInActionSpace.orientation.w==1);
    *p=reinterpret_cast<XrSpace>(3+info->subactionPath);return XR_SUCCESS;
}
API(xrGetActionStatePose)(XrSession,const XrActionStateGetInfo*,XrActionStatePose* p){p->isActive=true;return XR_SUCCESS;}
API(xrGetActionStateFloat)(XrSession,const XrActionStateGetInfo* get,XrActionStateFloat* p){
    p->isActive=true;
    // Confirm both fire inputs neutral on the gripped levers at step 3.
    // A release while the hands are free does not arm the weapons.
    p->currentState=get->action==triggerAction?(handStep==3?0.f:.5f):get->action==forceAction && handStep>=3 && handStep<=7?.11f:0;
    if(handStep==7 && get->action==triggerAction) p->isActive=false;
    return XR_SUCCESS;
}
API(xrGetActionStateBoolean)(XrSession,const XrActionStateGetInfo* get,XrActionStateBoolean* p){
    p->isActive=true;p->currentState=get->action==primaryAction && handStep!=3 && !releasePrimary;return XR_SUCCESS;
}
API(xrLocateSpace)(XrSpace which,XrSpace,XrTime time,XrSpaceLocation* p){
    CHECK(time==predicted);p->locationFlags=handStep==6?11:15;p->pose.orientation=handStep==5?ac6::leansWith({.10f,0,0}):ac6::Rot{0,0,0,1};
    auto v=ac6::minus(ac6::grips[which==reinterpret_cast<XrSpace>(6)?0:1],ac6::eyePoint);
    p->pose.position={v.x+(handStep==5?.10f:0),v.y,-v.z};
    return XR_SUCCESS;
}
API(xrStringToPath)(XrInstance,const char* s,XrPath* p){
    *p=strcmp(s,"/user/hand/right/input/thumbstick")==0?1:strcmp(s,"/user/hand/left")==0?3:2;return XR_SUCCESS;
}
API(xrSuggestInteractionProfileBindings)(XrInstance,const XrInteractionProfileSuggestedBinding* info){
    // Index 30 (12 for the fingers in the picture), WMR 18, Touch 27, each with the right stick first; a Vive wand 14 and no stick.
    const auto n=info->countSuggestedBindings;
    CHECK(info->suggestedBindings[0].binding==1?n==30 || n==18 || n==27:n==14);return XR_SUCCESS;
}
API(xrGetCurrentInteractionProfile)(XrSession,XrPath,XrInteractionProfileState* p){p->interactionProfile=XR_NULL_PATH;return XR_SUCCESS;}
API(xrPathToString)(XrInstance,XrPath,uint32_t,uint32_t*,char*){return XR_ERROR_PATH_INVALID;}
API(xrAttachSessionActionSets)(XrSession,const XrSessionActionSetsAttachInfo*){return XR_SUCCESS;}
API(xrApplyHapticFeedback)(XrSession,const XrHapticActionInfo* to,const XrHapticBaseHeader*){CHECK(to->subactionPath==2 || to->subactionPath==3);return XR_SUCCESS;}
API(xrStopHapticFeedback)(XrSession,const XrHapticActionInfo* to){CHECK(to->subactionPath==2 || to->subactionPath==3);return XR_SUCCESS;}
API(xrSyncActions)(XrSession,const XrActionsSyncInfo*){return xrFocused?XR_SUCCESS:XR_SESSION_NOT_FOCUSED;}
API(xrGetActionStateVector2f)(XrSession,const XrActionStateGetInfo* get,XrActionStateVector2f* s){
    s->isActive=get->action!=padAction;s->currentState.y=stickY;return XR_SUCCESS;
}
API(xrDestroyActionSet)(XrActionSet){++freed;return XR_SUCCESS;}
API(xrEnumerateSwapchainFormats)(XrSession,uint32_t cap,uint32_t* n,int64_t* f){
    *n=1;if(cap) *f=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;return XR_SUCCESS;
}
API(xrEnumerateViewConfigurationViews)(XrInstance,XrSystemId,XrViewConfigurationType,uint32_t cap,uint32_t* n,XrViewConfigurationView* v){
    *n=2;CHECK(cap==2);
    for(int i=0;i<2;++i) v[i].recommendedImageRectWidth=v[i].recommendedImageRectHeight=128+i*16;
    return XR_SUCCESS;
}
API(xrCreateSwapchain)(XrSession,const XrSwapchainCreateInfo* info,XrSwapchain* p){
    CHECK(allocated<3);
    Chain& c=eyes[allocated++];
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC d{};
    d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width=info->width;d.Height=info->height;
    d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;
    d.Format=DXGI_FORMAT(info->format);
    d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    CHECK(SUCCEEDED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&c.image))));
    *p=reinterpret_cast<XrSwapchain>(&c);return XR_SUCCESS;
}
API(xrEnumerateSwapchainImages)(XrSwapchain h,uint32_t cap,uint32_t* n,XrSwapchainImageBaseHeader* p){
    *n=1;if(cap) reinterpret_cast<XrSwapchainImageD3D12KHR*>(p)->texture=chain(h).image.Get();
    return XR_SUCCESS;
}
API(xrPollEvent)(XrInstance,XrEventDataBuffer* p){
    if(pending){
        XrEventDataReferenceSpaceChangePending e{XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING};
        e.session=reinterpret_cast<XrSession>(1);e.referenceSpaceType=XR_REFERENCE_SPACE_TYPE_LOCAL;
        e.changeTime=pending;pending=0;memcpy(p,&e,sizeof(e));return XR_SUCCESS;
    }
    if(!eventState) return XR_EVENT_UNAVAILABLE;
    XrEventDataSessionStateChanged event{XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED};
    event.state=eventState;memcpy(p,&event,sizeof(event));
    eventState=XR_SESSION_STATE_UNKNOWN;
    return XR_SUCCESS;
}
API(xrBeginSession)(XrSession,const XrSessionBeginInfo*){CHECK(!running);running=true;return XR_SUCCESS;}
API(xrEndSession)(XrSession){CHECK(running && !frame);running=false;return XR_SUCCESS;}
API(xrWaitFrame)(XrSession,const XrFrameWaitInfo*,XrFrameState* fs){
    CHECK(running && !frame);
    fs->predictedDisplayPeriod=framePeriod;
    ++waited;
    predicted+=framePeriod*periodsElapsed;
    fs->predictedDisplayTime=predicted;fs->shouldRender=render;return XR_SUCCESS;
}
API(xrBeginFrame)(XrSession,const XrFrameBeginInfo*){
    CHECK(!frame);frame=true;return discard?XR_FRAME_DISCARDED:XR_SUCCESS;
}
API(xrLocateViews)(XrSession,const XrViewLocateInfo* info,XrViewState* state,uint32_t cap,uint32_t* n,XrView* v){
    CHECK(frame && render && info->space==local && info->displayTime==predicted && cap==2);
    *n=2;state->viewStateFlags=tracked?15:3;
    for(int i=0;i<2;++i){
        float offset=i?.032f:-.032f;
        v[i].pose={{0,std::sin(headYaw*.5f),0,std::cos(headYaw*.5f)},
                   {headX+offset*std::cos(headYaw),0,headZ-offset*std::sin(headYaw)}};
        v[i].fov={-.91f,.82f,.8f,-.75f};
    }
    return XR_SUCCESS;
}
API(xrAcquireSwapchainImage)(XrSwapchain h,const XrSwapchainImageAcquireInfo*,uint32_t* p){
    CHECK(frame && !chain(h).state);chain(h).state=1;
    *p=((badRightImage && &chain(h)==&eyes[1]) ||
        (badHudImage && &chain(h)==&eyes[2]))?UINT32_MAX:0;
    return XR_SUCCESS;
}
API(xrWaitSwapchainImage)(XrSwapchain h,const XrSwapchainImageWaitInfo*){
    CHECK(chain(h).state==1);chain(h).state=2;return XR_SUCCESS;
}
API(xrReleaseSwapchainImage)(XrSwapchain h,const XrSwapchainImageReleaseInfo*){
    CHECK(chain(h).state==2);chain(h).state=0;return XR_SUCCESS;
}
API(xrEndFrame)(XrSession,const XrFrameEndInfo* end){
    CHECK(frame && end->displayTime==predicted && !eyes[0].state && !eyes[1].state && !eyes[2].state);
    frame=false;
    if(!end->layerCount){++empty;return XR_SUCCESS;}
    CHECK(end->layerCount<=2 && render && tracked);
    if(end->layers[end->layerCount-1]->type==XR_TYPE_COMPOSITION_LAYER_QUAD){
        auto q=reinterpret_cast<const XrCompositionLayerQuad*>(end->layers[end->layerCount-1]);
        float x=movedUi?.12f:0, y=movedUi?-.08f:0;
        float distance=movedUi?2.45f:2.f, width=movedUi?3.25f:2.8f;
        CHECK(q->space==local && q->eyeVisibility==XR_EYE_VISIBILITY_BOTH);
        CHECK(std::abs(q->pose.position.x-(anchorX+x*std::cos(anchorYaw)-distance*std::sin(anchorYaw)))<.00001f);
        CHECK(std::abs(q->pose.position.y-y)<.00001f);
        CHECK(std::abs(q->pose.position.z+x*std::sin(anchorYaw)+distance*std::cos(anchorYaw))<.00001f);
        CHECK(std::abs(q->pose.orientation.y-std::sin(anchorYaw*.5f))<.00001f);
        CHECK(q->size.width==width && q->size.height==width);
        CHECK(&chain(q->subImage.swapchain)==eyes+2 && q->subImage.imageRect.extent.width==256);
        CHECK(!q->subImage.imageRect.offset.x && !q->subImage.imageRect.offset.y);
    }
    if(end->layerCount==2){
        auto hud=reinterpret_cast<const XrCompositionLayerQuad*>(end->layers[1]);
        CHECK(hud->type==XR_TYPE_COMPOSITION_LAYER_QUAD && hud->space==local);
        CHECK(hud->layerFlags==XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT);
        ++huds;
    }
    auto layer=*end->layers;
    if(layer->type==XR_TYPE_COMPOSITION_LAYER_QUAD){
        auto q=reinterpret_cast<const XrCompositionLayerQuad*>(layer);
        CHECK(layer->space==local && q->pose.position.z<0 && q->eyeVisibility==XR_EYE_VISIBILITY_BOTH);
        CHECK(!q->layerFlags);
        ++panels;
    } else {
        CHECK(layer->space==local && layer->type==XR_TYPE_COMPOSITION_LAYER_PROJECTION);
        auto p=reinterpret_cast<const XrCompositionLayerProjection*>(layer);
        CHECK(p->viewCount==2);
        for(int i=0;i<2;++i){
            auto& v=p->views[i];
            CHECK(&chain(v.subImage.swapchain)==eyes+i && v.subImage.imageRect.extent.width==128+i*16);
            CHECK(std::abs(v.pose.position.x-(headX+(i?.032f:-.032f)*std::cos(headYaw)))<.00001f);
            CHECK(v.pose.orientation.y==std::sin(headYaw*.5f) && v.fov.angleRight==.82f);
        }
        ++projections;
    }
    return XR_SUCCESS;
}
API(xrDestroySwapchain)(XrSwapchain h){chain(h).image.Reset();++freed;return XR_SUCCESS;}
API(xrDestroySpace)(XrSpace){++freed;return XR_SUCCESS;}
API(xrDestroySession)(XrSession){CHECK(!frame);++freed;return XR_SUCCESS;}
API(xrDestroyInstance)(XrInstance){++freed;return XR_SUCCESS;}
}
#include "cinema_runtime.hpp"
// What the pilot has before an eye after xrEndFrame, RGBA by rows.
std::vector<unsigned char> pictureOf(ID3D12CommandQueue* queue,int index){
    using Microsoft::WRL::ComPtr;
    auto* texture=eyes[index].image.Get();
    const auto desc=texture->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT at{};UINT64 bytes=0;
    device->GetCopyableFootprints(&desc,0,1,0,&at,nullptr,nullptr,&bytes);
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
    D3D12_RESOURCE_DESC b{};
    b.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;b.Width=bytes;
    b.Height=b.DepthOrArraySize=b.MipLevels=b.SampleDesc.Count=1;b.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> down;ComPtr<ID3D12CommandAllocator> alloc;ComPtr<ID3D12GraphicsCommandList> list;ComPtr<ID3D12Fence> fence;
    CHECK(SUCCEEDED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&b,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&down))));
    CHECK(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc))));
    CHECK(SUCCEEDED(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&list))));
    D3D12_RESOURCE_BARRIER turn{};
    turn.Transition={texture,0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};
    list->ResourceBarrier(1,&turn);
    D3D12_TEXTURE_COPY_LOCATION from{texture,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},to{down.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    to.PlacedFootprint=at;
    list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
    std::swap(turn.Transition.StateBefore,turn.Transition.StateAfter);
    list->ResourceBarrier(1,&turn);
    CHECK(SUCCEEDED(list->Close()));
    ID3D12CommandList* lists[]={list.Get()};
    queue->ExecuteCommandLists(1,lists);
    CHECK(SUCCEEDED(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence))));
    CHECK(SUCCEEDED(queue->Signal(fence.Get(),1)) && SUCCEEDED(fence->SetEventOnCompletion(1,nullptr)));
    unsigned char* data=nullptr;
    CHECK(SUCCEEDED(down->Map(0,nullptr,reinterpret_cast<void**>(&data))));
    std::vector<unsigned char> out;
    for(UINT y=0;y<desc.Height;++y) out.insert(out.end(),data+at.Offset+y*at.Footprint.RowPitch,data+at.Offset+y*at.Footprint.RowPitch+desc.Width*4);
    down->Unmap(0,nullptr);
    return out;
}
// With the cabin the HUD is in the eyes and no layer lies over them (hud_glass.hpp). It is the one of this frame, whole and in both
// eyes, or none: nothing stays of an older one, and one that comes after the first eye goes on its layer. Returns the frames not shown.
int hudInTheEyes(ac6::Display& xr,const ervr::Dx12Frame& f,const ervr::HudFrame& hud,ac6::Seat& seat){
    struct Case {const char* name;bool first,second,told,right;float in;int over;};     // `in`: 1 in both eyes, 0 in none
    constexpr Case cases[]{{"no HUD",false,false,false,true,0,0},{"in time",true,false,true,true,1,0},{"none after it",false,false,false,true,0,0},
        {"after the first eye",false,true,true,true,0,1},{"none after that",false,false,false,true,0,0},{"in time, copyHud left out",true,false,false,true,1,0},
        {"in time, no second eye",true,false,false,false,0,0},{"none after the failure",false,false,false,true,0,0}};
    // Black, so that it hides the game's picture, which has the same blue everywhere.
    std::vector<unsigned char> bare[2];
    const int holes=empty;
    for(const auto& c:cases){
        const int sent=projections,over=huds,none=empty;
        auto t=xr.start(1);CHECK(t);
        auto p=seat.locate(t->time,{},t->eyes,1);CHECK(p);
        p->gameFov=1;p->gameAspect=1.77778f;
        xr.instruments(c.first?hud:ervr::HudFrame{});
        CHECK(xr.copy(f,*p,0));
        if(c.second) xr.instruments(hud);
        badRightImage=!c.right;
        CHECK(xr.copy(f,*p,1)==c.right);
        badRightImage=false;
        if(c.told) CHECK(xr.copyHud(f,hud));
        CHECK(eyes[2].state==(c.over?2:0));
        const auto look=xr.shown(*p,0);
        CHECK(bool(look)==c.right && (!look || look->panel==(c.over?eyes[2].image.Get():nullptr)));
        CHECK(xr.finish(&*p)==c.right && projections==sent+c.right && empty==none+!c.right && huds==over+c.over);
        if(!c.right) continue;
        for(int i=0;i<2;++i){
            const auto now=pictureOf(f.queue,i);
            if(bare[i].empty()) bare[i]=now;
            size_t world=0,hidden=0,seen=0;
            for(size_t k=0;k<now.size();k+=4){
                const bool game=std::abs(bare[i][k+2]-128)<=2;
                world+=game;
                hidden+=game && now[k]+now[k+1]+now[k+2]<24;
                seen+=game && std::abs(now[k+2]-128)<=2;
            }
            std::cout<<"HUD "<<c.name<<", eye "<<i<<": hides "<<hidden<<" and leaves "<<seen<<" of "<<world<<" pixels of the game\n";
            CHECK(world>now.size()/4/10);
            if(c.in>0) CHECK(hidden>world/5 && hidden+seen>world*97/100);
            else CHECK(hidden<=world/200 && seen>world*97/100);
        }
    }
    // The gauges are in the cockpit alone. A hitch, longer than what the hands hold lasts, does not put them on the HUD for the pair
    // after it; a flat picture does.
    const auto pair=[&](bool split){
        auto t=xr.start(1);CHECK(t);
        auto p=seat.locate(t->time,{},t->eyes,1);CHECK(p);
        p->gameFov=1;p->gameAspect=1.77778f;
        CHECK(xr.exclusiveActive()==split);
        CHECK(xr.copy(f,*p,0) && xr.copy(f,*p,1) && xr.finish(&*p) && xr.exclusiveActive());
    };
    pair(true);
    const auto usual=std::pair{framePeriod,periodsElapsed};
    framePeriod=11111111;periodsElapsed=45;
    CHECK(xr.start(1) && !xr.finish(nullptr) && xr.exclusiveActive());
    framePeriod=usual.first;periodsElapsed=usual.second;
    pair(true);
    CHECK(xr.start(1) && !xr.finish(nullptr,&f) && !xr.exclusiveActive());
    pair(false);
    return empty-holes;
}
bool testRuntime(const ervr::Dx12Frame& f,bool draw){
    device=f.device;
    {
        // Destroy the display first. The last queued stereo pair may still
        // sample both HUD textures until its blitter drains in ~Display().
        Microsoft::WRL::ComPtr<ID3D12Resource> bg[2],isolated;
        ac6::Display xr;
        CHECK(xr.open(f,true,draw?L"offline/addons/cockpit.ac6mesh":L""));
        auto menu=xr.start(1);
        CHECK(menu && menu->recenter && !xr.start(1));
        CHECK(!xr.finish(nullptr,&f) && panels==1);
        CHECK(xr.setUiPlane("120,-80,2450,3250"));
        movedUi=true;
        for(auto invalid:{"",",", "0,0,2000", "0,0,2000,2800,", "1.2,3,4,5", "0,0,0,2800",
                          "501,0,2000,2800","0,-501,2000,2800","0,0,2000,5001","2147483648,0,2000,2800"})
            CHECK(!xr.setUiPlane(invalid));
        CHECK(xr.start(1) && !xr.setUiPlane("0,0,2000,2800"));
        CHECK(!xr.finish(nullptr,&f) && panels==2);
        xr.simulatedKeys[5]=true;
        render=false;CHECK(!xr.start(1) && empty==1 && !xr.showingPilot());
        xr.simulatedKeys[5]=false;
        render=true;tracked=false;CHECK(!xr.start(1) && empty==2);
        tracked=true;discard=true;
        ac6::Seat seat;
        auto a=xr.start(1);CHECK(a);
        auto pair=seat.locate(a->time,{},a->eyes,1);CHECK(pair);
        CHECK(xr.copy(f,*pair,0) && !xr.copy(f,*pair,0));
        CHECK(eyes[0].state==2 && !eyes[1].state);
        CHECK(!xr.finish(&*pair) && empty==3);
        discard=false;
        auto b=xr.start(1);CHECK(b && !xr.copy(f,*pair,1));
        auto complete=seat.locate(b->time,{},b->eyes,1);CHECK(complete);
        CHECK(xr.copy(f,*complete,0) && !xr.shown(*complete,0));
        CHECK(xr.copy(f,*complete,1) && xr.shown(*complete,0) && !xr.shown(*complete,1)->panel && !xr.shown(*complete,2) && !xr.shown(*pair,0));
        CHECK(xr.shown(*complete,0)->eye!=xr.shown(*complete,1)->eye);
        CHECK(xr.finish(&*complete) && !xr.shown(*complete,0));
        CHECK(projections==1);
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        auto desc=f.backBuffer->GetDesc();
        for(auto& buffer:bg)
            CHECK(SUCCEEDED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&buffer))));
        CHECK(SUCCEEDED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,nullptr,IID_PPV_ARGS(&isolated))));
        ervr::HudFrame hud{true,bg[0].Get(),bg[1].Get(),f.format,f.width,f.height};
        for(unsigned i=0;i<64;++i){
            if(i==57){
                CHECK(xr.setUiPlane("0,0,2000,2800"));
                movedUi=false;
            }
            handStep=i;
            xr.simulatedKeys[0]=i!=8;
            // A shared edge resets both eyes once. A held key spanning dashboard focus loss is not a fresh press.
            // The stick held down is the shift control and never moves the view.
            xr.simulatedKeys[1]=(i>=40 && i<45) || (i>=49 && i<52) || i==56;
            xr.simulatedKeys[5]=(i>=2 && i<=5) || i==8 || i==9 || i==12 || i==49 || i==50;
            xr.simulatedKeys[7]=i==5 || i==6 || i==9 || i==18;
            xr.simulatedKeys[8]=i==15 || i==16 || i==20;
            xr.simulatedKeys[9]=i==22 || i==23 || i==28 || i==33;
            xr.simulatedKeys[4]=i==2 || i==46 || (i>=49 && i<52) || i==62;
            xrFocused=i!=49;
            headX=.003f*i;
            headYaw=i<9?0.f:.6f*std::sin(.14f*i);
            stickY=i==8 || (i>=10 && i<20) || i==26 || i==40 || (i>=49 && i<52)?-1.f:0.f;
            if(i==30) pending=predicted+5;
            if(i==31) pending=predicted+6; // Do not overwrite the first effective time.
            if(i==35) pending=predicted;   // Duplicate of the applied change.
            auto t=xr.start(1); CHECK(t);
            CHECK(xr.showingPilot()==(xr.hasPilot() && i>=2 && i<12));
            CHECK(t->filterBob==(draw && i>=5 && i<15));
            // The gauges in the cockpit only, always but for a cut (F4) and a dark cabin (F3).
            CHECK(xr.exclusiveActive()==(draw && !(i>=15 && i<20) && !(i>=22 && i<33)));
            CHECK(xr.cinemaActive()==(draw && i>=15 && i<20));
            CHECK(xr.damageLevel()==(!draw || i<22 || i>=33?0:i<28?1:2));
            CHECK(t->recenter==(i==34 || i==36 || i==40 || i==56));
            if(t->recenter){anchorX=headX;anchorYaw=headYaw;seat.recenter();}
            auto p=seat.locate(t->time,{},t->eyes,1); CHECK(p);
            CHECK(std::abs(p->panel.position.x-(anchorX-2*std::sin(anchorYaw)))<.00001f);
            p->gameFov=1; p->gameAspect=1.77778f;
            xr.instruments(hud);
            if(i==1){
                // Already isolated by the producer. No duplicate transfer or
                // clearing of the independently positioned UI is permitted.
                ac6::WorldMarker goal{ac6::MarkerKind::goal,1,{0,0,12},
                                      {p->time,{0,0,.25f,.25f},{true,true}}};
                CHECK(xr.prepareMarkers(*p,isolated.Get(),{&goal,1}));
                ac6::HudTransfer conflict{};
                CHECK(!xr.copy(f,*p,0,&conflict));
            }
            CHECK(xr.copy(f,*p,0) && !xr.copyHud(f,hud));
            ac6::HudTransfer late{};
            CHECK(!xr.copy(f,*p,1,&late));
            CHECK(xr.copy(f,*p,1) && xr.copyHud(f,hud) && !xr.copyHud(f,hud));
            // With the cabin the HUD is in the eyes and its layer is left alone; it is there for a cutscene (F4), for a dark cabin (F3),
            // which does not show it, and without a cabin.
            const bool dark=draw && i>=28 && i<33,inEyes=draw && !dark && !(i>=15 && i<20);
            CHECK(eyes[0].state==2 && eyes[1].state==2 && eyes[2].state==(inEyes?0:2));
            const auto window=xr.shown(*p,1);
            CHECK(window && window->panel==(inEyes || dark?nullptr:eyes[2].image.Get()));
            CHECK(window && window->eye && std::abs(window->size.width/window->size.height-float(hud.width)/hud.height)<.01f);
            const int over=huds;
            CHECK(xr.finish(&*p) && huds==over+!(inEyes || dark));
            auto pad=xr.pad();
            CHECK(bool(pad)==(draw && ((i>=2 && i<8) || (i>=46 && i<49) || i>=62)));
            if(pad){
                // At 6 the runtime does not see the hands: what they hold stays as it was. At 7 a controller sleeps.
                bool latched=i>=4 && i<=6;
                CHECK(pad->bLeftTrigger==(latched?128:0) && pad->bRightTrigger==(latched?128:0));
                CHECK(pad->wButtons==(latched?(XINPUT_GAMEPAD_X|XINPUT_GAMEPAD_A):0));     // the lower buttons
                CHECK(pad->sThumbLX==(i==5 || i==6?32767:0) && pad->sThumbRX==pad->sThumbLX);
            }
        }
        CHECK(projections==65);
        if(draw){
            // HUD transfers must never submit a partial projection. Exercise
            // Display::finish after an eye interruption and a missing HUD,
            // then confirm that a complete pair and legacy path still submit.
            const int prior=empty;
            enum Transfer { interrupted, absent, mismatch, completeHud, legacy,
                            rightFault, quadFault, restored, transfers };
            int sent=0;
            for(unsigned k=0;k<transfers;++k){
                auto t=xr.start(1); CHECK(t);
                auto p=seat.locate(t->time,{},t->eyes,1); CHECK(p);
                p->gameFov=1; p->gameAspect=1.77778f;
                ac6::Rect uv{0,0,1,1};
                ac6::WorldMarker goal{k>=rightFault?ac6::MarkerKind::distance:ac6::MarkerKind::enemyLock,11,{0,0,12},
                                      {p->time,uv,{true,true}}};
                D3D12_RECT r{110,110,124,111};
                ac6::MarkerInk ink{goal.kind,goal.id,uv,p->time,12,true,{&r,1}};
                ac6::HudTransfer transfer{hud,{p->time,hud.tex,hud.width,hud.height,true},
                    isolated.Get(),{&ink,1},{&goal,1}};
                xr.instruments(hud);
                CHECK(xr.copy(f,*p,0,k==legacy?nullptr:&transfer));
                badRightImage=k==rightFault;
                const bool right=k!=interrupted && xr.copy(f,*p,1);
                CHECK(right==(k!=interrupted && k!=rightFault));
                badRightImage=false;
                if(k==mismatch){
                    auto different=hud;
                    std::swap(different.tex,different.texOverWhite);
                    CHECK(!xr.copyHud(f,different));
                }
                if(k==completeHud || k==quadFault || k==restored){
                    badHudImage=k==quadFault;
                    CHECK(xr.copyHud(f,hud)==!badHudImage);
                    badHudImage=false;
                }
                const bool publish=k==completeHud || k==legacy || k==restored;
                // Marks that were cut out of the HUD go with its layer; without any it is in the eyes.
                CHECK(eyes[2].state==(k==completeHud || k==quadFault || k==restored?2:0));
                const int over=huds;
                // Even if the caller supplies a complete pose, an incomplete
                // image pair or unmasked quad must not reach xrEndFrame.
                CHECK(xr.finish(k==interrupted?nullptr:&*p)==publish);
                sent+=publish;
                CHECK(empty==prior+int(k+1)-sent && projections==65+sent && !xr.failed() && huds==over+(k==completeHud || k==restored));
                CHECK(!eyes[0].state && !eyes[1].state && !eyes[2].state);
            }
            std::cout<<"PASS partial marker transfer discarded, complete and legacy recovered\n";
            std::cout<<"PASS distance right and quad failures submitted zero layers; next pair restored\n";
        }
        if(draw){
            using namespace ac6;
            using namespace ac6::actor_identity;
            enum Case { firstValid, wrongActor, released, friendly, duplicate, staleStamp, behind,
                monocular, shifted, wrongImage, wrongSource, isolatedMode, noConnection, invalidFrame,
                otherDevice, differentElement, consumed, interrupted, missingHud, lastValid };
            const int prior=empty,before=projections;
            unsigned sent=0,skipped=0;
            for(unsigned k=0;k<=lastValid;++k){
                if(k==lastValid){
                    eventState=XR_SESSION_STATE_STOPPING;
                    CHECK(!xr.start(1) && !running && !frame);
                    eventState=XR_SESSION_STATE_READY;
                }
                auto t=xr.start(1); CHECK(t);
                if(k==lastValid){
                    CHECK(t->recenter);
                    anchorX=headX;anchorYaw=headYaw;seat.recenter();
                }
                auto p=seat.locate(t->time,{},t->eyes,1); CHECK(p);
                p->gameFov=1; p->gameAspect=1.77778f;
                liveLock.open(t->time);
                Revision stamp{5,k+1,t->time};
                Actor rows[3]{{stamp,9,22,8070,9,Relation::friendly},
                    {stamp,10,0,8070,9,k==friendly?Relation::friendly:Relation::hostile},
                    {stamp,k==duplicate?10u:11u,0,8070,9,Relation::hostile}};
                Snapshot snap{{stamp,22,9},rows,{stamp,9,k==wrongActor?11u:10u,
                                                 k==released?State::released:State::locked}};
                MarkerKey key{{t->time,5,k+1},2,10,MarkerKind::enemyLock};
                MarkerAnchor anchor{key,{0,0,k==behind?-12.f:12.f},k==monocular?1u:3u};
                LiveLock::Widget widget{key,17,40,128,128,true};
                if(k==differentElement)++widget.key.element;
                if(k==staleStamp)--anchor.key.stamp.time;
                if(k==invalidFrame)++widget.coreFrame;
                if(k==shifted)widget.centreX=8;
                huddelta::reticle::Draft draft;
                CHECK(draft.begin(17,40,f.width,f.height));
                draft.lines(17,f.width,f.height,0,f.height);
                draft.note(124,125,0,255,255);
                draft.note(125,125,0,0,0x40000040);
                UINT plane=f.width*f.height;
                std::vector<unsigned char> bytes(8*plane);
                unsigned ix=f.width*125+124;
                auto pixel=[&](unsigned i,unsigned value){memcpy(bytes.data()+4*i,&value,4);};
                pixel(ix,255);pixel(ix+1,0x40000040);
                pixel(ix+plane,0xffffffffu);pixel(ix+plane+1,k==wrongImage?0:0xffffffffu);
                huddelta::reticle::Final image{17,f.width,f.height,4*f.width,40,4*plane,bytes};
                bool got=k!=noConnection && liveLock.observe(stamp,snap,anchor,widget,
                    k==otherDevice?nullptr:f.queue,hud,draft,image,1,1);
                CHECK(got==(k==firstValid || k==behind || k==wrongSource || k==isolatedMode || k>=consumed));
                auto check=hud;
                if(k==wrongSource)std::swap(check.tex,check.texOverWhite);
                if(k==consumed) CHECK(!liveLock.observe(stamp,snap,anchor,widget,f.queue,hud,draft,image,1,1));
                auto transfer=liveLock.take(*p,f,check,k==isolatedMode);
                CHECK(bool(transfer)==(k==firstValid || k>=interrupted));
                CHECK(!liveLock.take(*p,f,check,false));
                xr.instruments(hud);
                CHECK(xr.copy(f,*p,0,transfer?&transfer->packet:nullptr));
                const bool cut=bool(transfer);
                const int over=huds;
                transfer.reset();
                bool right=k!=interrupted;
                if(right) CHECK(xr.copy(f,*p,1));
                if(right && k!=missingHud) CHECK(xr.copyHud(f,hud));
                bool submit=right && k!=missingHud;
                CHECK(xr.finish(right?&*p:nullptr)==submit);
                if(submit) ++sent; else ++skipped;
                CHECK(empty==prior+int(skipped) && projections==before+int(sent) && huds==over+(submit && cut));
                CHECK(!eyes[0].state && !eyes[1].state && !eyes[2].state);
            }
            std::cout<<"PASS 20 same-ticket lock transfer tests, "<<sent<<" submissions, "<<skipped<<" dropped\n";
        }
        const int hudHoles=draw?hudInTheEyes(xr,f,hud,seat):0;
        CHECK(hudHoles==(draw?2:0));
        const int cinemaHoles=hudHoles+(draw?cinemaTransitions(xr,f):0);
        if(draw){
            CHECK(xr.beginFitting() && xr.showingPilot() && !xr.pad());
            for(int j=0;j<3;++j){
                releasePrimary=j==1; // held at entry, release, then a new toggle
                auto t=xr.start(1);CHECK(t);
                auto p=seat.locate(t->time,{},t->eyes,1);CHECK(p);
                xr.fittingPanel(hud.tex);
                CHECK(xr.copy(f,*p,0) && xr.copy(f,*p,1) && xr.finish(&*p));
                CHECK(!xr.pad() && xr.showingPilot()==(j<2));
            }
        }
        eventState=XR_SESSION_STATE_STOPPING;CHECK(!xr.start(1) && !running && !xr.pad());
        eventState=XR_SESSION_STATE_READY;auto again=xr.start(1);CHECK(again && again->recenter);
        CHECK(!xr.finish() && empty==cinemaHoles+(draw?11:4));
        int before=projections, holes=empty;
        ac6::Pair prior=*complete;
        int rejected=0,restored=0,discardedOK=0;
        bool resetAfterStop=false;
        for(int k=0;k<32;++k){
            framePeriod=k<8?12500000:k<19?11111111:8333333; // 80 / 90 / 120 Hz
            periodsElapsed=k%4==3?2:1;
            if(k==8 || k==19){
                eventState=XR_SESSION_STATE_STOPPING;
                CHECK(!xr.start(1) && !running && !frame);
                CHECK(!xr.start(1) && !running && !frame);
                eventState=XR_SESSION_STATE_READY;resetAfterStop=true;
            }
            if(k==5){render=false;CHECK(!xr.start(1) && !frame);render=true;++holes;}
            if(k==13){bool gap=false;tracked=false;CHECK(!xr.start(1,&gap) && gap && !frame);tracked=true;++holes;}
            headX=.03f*k;headYaw=.013f*k;
            discard=(k==11 || k==25);
            auto previous=predicted;
            auto tc=xr.start(1);CHECK(tc && tc->time-previous==framePeriod*periodsElapsed);
            if(resetAfterStop){
                CHECK(tc->recenter);
                anchorX=headX;anchorYaw=headYaw;seat.recenter();++restored;resetAfterStop=false;
            }
            ac6::Limits fit{};
            fit.fitProjection=true;
            auto pc=seat.locate(tc->time,{},tc->eyes,16.f/9,fit);
            CHECK(pc && pc->verticalFov()<1.60f && pc->verticalFov()>1.55f);
            pc->gameFov=1;pc->gameAspect=16.f/9;
            CHECK(!xr.copy(f,prior,0));
            auto stale=*pc;
            stale.eye[0]=prior.eye[0];
            ac6::WorldMarker marker{ac6::MarkerKind::goal,1,{0,0,12},
                                    {pc->time,{0,0,.25f,.25f},{true,true}}};
            CHECK(!xr.prepareMarkers(stale,isolated.Get(),{&marker,1}));
            if(k==0)CHECK(xr.prepareMarkers(*pc,isolated.Get(),{&marker,1}));
            CHECK(!xr.copy(f,stale,0));
            CHECK(xr.copy(f,*pc,0));
            CHECK(!xr.copy(f,prior,1));++rejected;
            auto mixed=*pc;
            mixed.eye[1]=prior.eye[1]; // old eye inside a matching outer pair ticket
            CHECK(!xr.copy(f,mixed,1) && !eyes[1].state);
            CHECK(xr.copy(f,*pc,1));
            if(k==15){
                CHECK(!xr.finish(&mixed) && !frame);++holes;
            }else if(k==9){
                CHECK(!xr.finish(&prior) && !frame);++holes;
            }else{
                CHECK(xr.finish(&*pc));++before;if(discard)++discardedOK;
            }
            CHECK(projections==before && empty==holes && !xr.failed());
            CHECK(!eyes[0].state && !eyes[1].state && !eyes[2].state);
            prior=*pc;discard=false;
        }
        std::cout<<"Stereo simulation: rejected old tickets="<<rejected<<" mixed eye fields="<<2*rejected
                 <<" STOPPING/READY restored="<<restored<<" discarded current accepted="<<discardedOK<<"\n";
        CHECK(rejected==32 && restored==2 && discardedOK==2 && !frame);
        CHECK(empty==cinemaHoles+(draw?15:8) && waited<300);
        // End the first window without any extra GPU work.
        render=false;
        while(waited<300) CHECK(!xr.start(1));
        CHECK(xr.lastTotals.stereo==unsigned(projections) && xr.lastTotals.empty==unsigned(empty));
        CHECK(xr.lastTotals.missingHud==(draw?4u:0u));
        periodsElapsed=1;framePeriod=11111111;
        for(int i=1;i<=300;++i){
            if(i==299){
                eventState=XR_SESSION_STATE_STOPPING;CHECK(!xr.start(1));
                predicted+=500000000; // not part of the frame cadence
                eventState=XR_SESSION_STATE_READY;
            }
            periodsElapsed=i==298?3:1;
            render=i>292;
            if(!render){CHECK(!xr.start(1));continue;}
            stickY=i<=295?-1.f:0.f;
            if(i==293){
                bool gap=false;tracked=false;
                CHECK(!xr.start(1,&gap) && gap && !frame);
                tracked=true;continue;
            }
            auto t=xr.start(1);CHECK(t);
            CHECK(t->recenter==(i==299));
            if(i==299){CHECK(t->recenter);seat.recenter();}
            ac6::Limits fit{};fit.fitProjection=true;
            auto p=seat.locate(t->time,{},t->eyes,16.f/9,fit);CHECK(p);
            p->gameFov=1;p->gameAspect=16.f/9;
            CHECK(!xr.copy(f,*p,1) && !eyes[1].state);
            CHECK(xr.copy(f,*p,0));
            auto other=f;--other.width;CHECK(!xr.copy(other,*p,1));
            other=f;other.backBuffer=bg[0].Get();CHECK(!xr.copy(other,*p,1) && !eyes[1].state);
            // No second replay, or a right target that cannot be copied.
            badRightImage=i==298;
            bool right=i!=295 && xr.copy(f,*p,1);
            CHECK(right==(i!=295 && i!=298));
            CHECK(xr.finish(right?&*p:nullptr)==right);
            badRightImage=false;
            CHECK(!frame && !xr.failed() && !eyes[0].state && !eyes[1].state && !eyes[2].state);
        }
        auto s=xr.lastTotals;
        CHECK(waited==600 && s.stereo==5 && !s.flat && s.empty==295);
        CHECK(s.partial==2 && s.suppressed==292 && s.gaps==1 && s.late==1 && !s.missingHud);
        CHECK(s.longest==3*framePeriod && s.rightBlitFailures==1);
        std::cout<<"PASS 300 waits: stereo="<<s.stereo<<" empty="<<s.empty
                 <<" leftOnly="<<s.partial<<" noRender="<<s.suppressed<<" gaps="<<s.gaps
                 <<" late="<<s.late<<" longest_ns="<<s.longest<<" rightBlitFailures="<<s.rightBlitFailures<<"\n";
    }
    return freed==9 && SUCCEEDED(device->GetDeviceRemovedReason());
}
