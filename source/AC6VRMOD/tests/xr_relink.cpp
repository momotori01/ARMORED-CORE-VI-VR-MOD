// A connection to the headset that breaks, and the way back, without a headset: the rules (relink::Retry), and the real
// Display on a scripted OpenXR runtime that dies in every place a frame has, stays away, refuses, and comes back. The
// runtime counts its handles: nothing may be used after it was destroyed, nothing may be left over.
//
//   xr_relink_test <cockpit.ac6mesh> <scratch dir>
#include "xr.hpp"
#include "log.h"
#include <atomic>
#include <dxgi1_4.h>
#include <iostream>
#include <map>
#include <mutex>
#include <set>

#define CHECK(x) do{if(!(x)){std::cerr<<"xr_relink line "<<__LINE__<<" "<<#x<<" ("<<part<<")\n";std::exit(2);}}while(false)
namespace {
using namespace ac6;
std::string part = "rules";
using Microsoft::WRL::ComPtr;

// ---- the scripted runtime
enum class Die { no, wait, begin, locate, acquire, image, stall, release, end, poll, lossEvent, instanceEvent, exitEvent, notice };
struct {
    std::recursive_mutex lock;
    ID3D12Device* device{};
    std::atomic<bool> there{true};         // a runtime answers
    std::atomic<bool> headset{true};       // and has a headset
    std::atomic<int> refuse{};             // so many of the next xrCreateSession fail
    bool refuseImages{};
    int64_t format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    uint32_t side = 128, most = 0;
    Die die = Die::no;
    bool dead{};                           // the connection is gone: every call says so
    std::atomic<unsigned> creates{};       // xrCreateInstance calls
    uintptr_t next = 1000;
    std::map<uintptr_t, char> live;        // handle -> kind
    std::map<uintptr_t, std::vector<ComPtr<ID3D12Resource>>> images;
    std::map<uintptr_t, XrExtent2Di> size;
    std::vector<XrEventDataBuffer> events;
    uintptr_t session{};
    XrTime time{};
    bool open{}, begun{};
    unsigned pairs{}, panels{}, empty{};
    ID3D12CommandQueue* queue{};
    ComPtr<ID3D12Fence> fence;
    UINT64 count{};
} rt;
using Lock = std::lock_guard<std::recursive_mutex>;
template<class T> T make(char kind) {
    Lock hold(rt.lock);
    rt.live[++rt.next] = kind;
    return reinterpret_cast<T>(rt.next);
}
template<class T> void need(T handle, char kind) {
    Lock hold(rt.lock);
    const auto it = rt.live.find(reinterpret_cast<uintptr_t>(handle));
    CHECK(it != rt.live.end() && it->second == kind);
}
template<class T> XrResult gone(T handle, char kind) {
    need(handle, kind);
    Lock hold(rt.lock);
    rt.live.erase(reinterpret_cast<uintptr_t>(handle));
    return XR_SUCCESS;
}
void sessionEvent(XrSessionState state) {
    XrEventDataSessionStateChanged e{XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED};
    e.session = reinterpret_cast<XrSession>(rt.session);
    e.state = state;
    XrEventDataBuffer b{XR_TYPE_EVENT_DATA_BUFFER};
    memcpy(&b, &e, sizeof(e));
    rt.events.push_back(b);
}
// This call is the one that fails?
bool dies(Die here) {
    if (rt.die != here) return false;
    rt.die = Die::no;
    return rt.dead = true;
}
XrResult XRAPI_CALL requirements(XrInstance i, XrSystemId, XrGraphicsRequirementsD3D12KHR* p) {
    need(i, 'i');
    p->adapterLuid = rt.device->GetAdapterLuid();
    p->minFeatureLevel = D3D_FEATURE_LEVEL_11_0;
    return XR_SUCCESS;
}
}
#define API(name) XrResult XRAPI_CALL name
extern "C" {
API(xrCreateInstance)(const XrInstanceCreateInfo*, XrInstance* p) {
    ++rt.creates;
    if (!rt.there) return XR_ERROR_RUNTIME_UNAVAILABLE;
    *p = make<XrInstance>('i');
    return XR_SUCCESS;
}
API(xrDestroyInstance)(XrInstance i) { return gone(i, 'i'); }
API(xrGetInstanceProcAddr)(XrInstance i, const char*, PFN_xrVoidFunction* p) {
    need(i, 'i');
    *p = reinterpret_cast<PFN_xrVoidFunction>(requirements);
    return XR_SUCCESS;
}
API(xrGetSystem)(XrInstance i, const XrSystemGetInfo*, XrSystemId* p) {
    need(i, 'i');
    if (!rt.headset) return XR_ERROR_FORM_FACTOR_UNAVAILABLE;
    *p = 1;
    return XR_SUCCESS;
}
API(xrCreateSession)(XrInstance i, const XrSessionCreateInfo* info, XrSession* p) {
    need(i, 'i');
    if (rt.refuse > 0) { --rt.refuse; return XR_ERROR_RUNTIME_FAILURE; }
    rt.queue = static_cast<const XrGraphicsBindingD3D12KHR*>(info->next)->queue;
    *p = make<XrSession>('s');
    rt.session = reinterpret_cast<uintptr_t>(*p);
    rt.dead = rt.begun = rt.open = false;
    rt.time = 1'000'000'000'000 * (3 - rt.creates % 3);  // every runtime counts from a moment of its own: also backwards
    rt.events.clear();
    sessionEvent(XR_SESSION_STATE_READY);
    return XR_SUCCESS;
}
API(xrDestroySession)(XrSession s) { return gone(s, 's'); }
API(xrCreateReferenceSpace)(XrSession s, const XrReferenceSpaceCreateInfo*, XrSpace* p) { need(s, 's'); *p = make<XrSpace>('p'); return XR_SUCCESS; }
API(xrCreateActionSpace)(XrSession s, const XrActionSpaceCreateInfo*, XrSpace* p) { need(s, 's'); *p = make<XrSpace>('p'); return XR_SUCCESS; }
API(xrDestroySpace)(XrSpace s) { return gone(s, 'p'); }
API(xrCreateActionSet)(XrInstance i, const XrActionSetCreateInfo*, XrActionSet* p) { need(i, 'i'); *p = make<XrActionSet>('a'); return XR_SUCCESS; }
API(xrDestroyActionSet)(XrActionSet s) { return gone(s, 'a'); }
API(xrCreateAction)(XrActionSet s, const XrActionCreateInfo*, XrAction* p) { need(s, 'a'); Lock hold(rt.lock); *p = reinterpret_cast<XrAction>(++rt.next); return XR_SUCCESS; }
API(xrStringToPath)(XrInstance i, const char*, XrPath* p) { need(i, 'i'); Lock hold(rt.lock); *p = ++rt.next; return XR_SUCCESS; }
API(xrPathToString)(XrInstance, XrPath, uint32_t, uint32_t* n, char*) { *n = 0; return XR_ERROR_PATH_INVALID; }
API(xrGetCurrentInteractionProfile)(XrSession s, XrPath, XrInteractionProfileState* p) { need(s, 's'); p->interactionProfile = XR_NULL_PATH; return XR_SUCCESS; }
API(xrSuggestInteractionProfileBindings)(XrInstance i, const XrInteractionProfileSuggestedBinding*) { need(i, 'i'); return XR_SUCCESS; }
API(xrAttachSessionActionSets)(XrSession s, const XrSessionActionSetsAttachInfo* a) { need(s, 's'); need(a->actionSets[0], 'a'); return XR_SUCCESS; }
API(xrSyncActions)(XrSession s, const XrActionsSyncInfo*) { need(s, 's'); return rt.dead ? XR_ERROR_SESSION_LOST : XR_SUCCESS; }
API(xrGetActionStatePose)(XrSession s, const XrActionStateGetInfo*, XrActionStatePose* p) { need(s, 's'); p->isActive = false; return XR_SUCCESS; }
API(xrGetActionStateFloat)(XrSession s, const XrActionStateGetInfo*, XrActionStateFloat* p) { need(s, 's'); p->isActive = false; p->currentState = 0; return XR_SUCCESS; }
API(xrGetActionStateBoolean)(XrSession s, const XrActionStateGetInfo*, XrActionStateBoolean* p) { need(s, 's'); p->isActive = false; p->currentState = false; return XR_SUCCESS; }
API(xrGetActionStateVector2f)(XrSession s, const XrActionStateGetInfo*, XrActionStateVector2f* p) { need(s, 's'); p->isActive = false; p->currentState = {}; return XR_SUCCESS; }
API(xrApplyHapticFeedback)(XrSession s, const XrHapticActionInfo*, const XrHapticBaseHeader*) { need(s, 's'); return XR_SUCCESS; }
API(xrStopHapticFeedback)(XrSession s, const XrHapticActionInfo*) { need(s, 's'); return XR_SUCCESS; }
API(xrLocateSpace)(XrSpace s, XrSpace b, XrTime, XrSpaceLocation* p) { need(s, 'p'); need(b, 'p'); p->locationFlags = 0; return XR_SUCCESS; }
API(xrEnumerateSwapchainFormats)(XrSession s, uint32_t cap, uint32_t* n, int64_t* f) { need(s, 's'); *n = 1; if (cap) *f = rt.format; return XR_SUCCESS; }
API(xrEnumerateViewConfigurationViews)(XrInstance i, XrSystemId, XrViewConfigurationType, uint32_t, uint32_t* n, XrViewConfigurationView* v) {
    need(i, 'i');
    *n = 2;
    for (int k = 0; k < 2; ++k) {
        v[k].recommendedImageRectWidth = v[k].recommendedImageRectHeight = rt.side;
        v[k].maxImageRectWidth = v[k].maxImageRectHeight = rt.most;
    }
    return XR_SUCCESS;
}
API(xrCreateSwapchain)(XrSession s, const XrSwapchainCreateInfo* info, XrSwapchain* p) {
    need(s, 's');
    if (rt.refuseImages) { rt.refuseImages = false; return XR_ERROR_OUT_OF_MEMORY; }
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = info->width;
    d.Height = info->height;
    d.DepthOrArraySize = d.MipLevels = 1;
    d.SampleDesc.Count = 1;
    d.Format = DXGI_FORMAT(info->format);
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    *p = make<XrSwapchain>('c');
    auto& mine = rt.images[reinterpret_cast<uintptr_t>(*p)];
    mine.resize(1);
    rt.size[reinterpret_cast<uintptr_t>(*p)] = {int32_t(info->width), int32_t(info->height)};
    CHECK(SUCCEEDED(rt.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(&mine[0]))));
    return XR_SUCCESS;
}
API(xrDestroySwapchain)(XrSwapchain c) {
    rt.images.erase(reinterpret_cast<uintptr_t>(c));
    return gone(c, 'c');
}
API(xrEnumerateSwapchainImages)(XrSwapchain c, uint32_t cap, uint32_t* n, XrSwapchainImageBaseHeader* p) {
    need(c, 'c');
    *n = 1;
    if (cap) reinterpret_cast<XrSwapchainImageD3D12KHR*>(p)->texture = rt.images[reinterpret_cast<uintptr_t>(c)][0].Get();
    return XR_SUCCESS;
}
API(xrPollEvent)(XrInstance i, XrEventDataBuffer* p) {
    need(i, 'i');
    if (dies(Die::poll)) return XR_ERROR_INSTANCE_LOST;
    if (rt.die == Die::lossEvent) { rt.die = Die::no; sessionEvent(XR_SESSION_STATE_LOSS_PENDING); }
    if (rt.die == Die::exitEvent) { rt.die = Die::no; sessionEvent(XR_SESSION_STATE_STOPPING); sessionEvent(XR_SESSION_STATE_IDLE); sessionEvent(XR_SESSION_STATE_EXITING); }
    if (rt.die == Die::instanceEvent) {
        rt.die = Die::no;
        XrEventDataInstanceLossPending e{XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING};
        XrEventDataBuffer b{XR_TYPE_EVENT_DATA_BUFFER};
        memcpy(&b, &e, sizeof(e));
        rt.events.push_back(b);
    }
    if (rt.events.empty()) return XR_EVENT_UNAVAILABLE;
    *p = rt.events.front();
    rt.events.erase(rt.events.begin());
    return XR_SUCCESS;
}
API(xrBeginSession)(XrSession s, const XrSessionBeginInfo*) { need(s, 's'); CHECK(!rt.open); rt.open = true; return XR_SUCCESS; }
API(xrEndSession)(XrSession s) { need(s, 's'); CHECK(rt.open); rt.open = false; return XR_SUCCESS; }
API(xrWaitFrame)(XrSession s, const XrFrameWaitInfo*, XrFrameState* fs) {
    need(s, 's');
    if (rt.dead || dies(Die::wait)) return XR_ERROR_SESSION_LOST;
    CHECK(rt.open);
    fs->predictedDisplayPeriod = 11'111'111;
    fs->predictedDisplayTime = rt.time += 11'111'111;
    fs->shouldRender = true;
    if (rt.die == Die::notice) return XR_SESSION_LOSS_PENDING;  // "still works, not for long"
    return XR_SUCCESS;
}
API(xrBeginFrame)(XrSession s, const XrFrameBeginInfo*) {
    need(s, 's');
    if (rt.dead || dies(Die::begin)) return XR_ERROR_RUNTIME_FAILURE;
    CHECK(!rt.begun);
    rt.begun = true;
    return XR_SUCCESS;
}
API(xrLocateViews)(XrSession s, const XrViewLocateInfo* info, XrViewState* state, uint32_t, uint32_t* n, XrView* v) {
    need(s, 's');
    need(info->space, 'p');
    if (rt.dead || dies(Die::locate)) return XR_ERROR_SESSION_LOST;
    *n = 2;
    state->viewStateFlags = 15;
    for (int i = 0; i < 2; ++i) {
        v[i].pose = {{0, 0, 0, 1}, {i ? .032f : -.032f, 1.2f, 0}};
        v[i].fov = {-.9f, .9f, .9f, -.9f};
    }
    return XR_SUCCESS;
}
API(xrAcquireSwapchainImage)(XrSwapchain c, const XrSwapchainImageAcquireInfo*, uint32_t* p) {
    need(c, 'c');
    if (rt.dead || dies(Die::acquire)) return XR_ERROR_SESSION_LOST;
    *p = 0;
    return XR_SUCCESS;
}
API(xrWaitSwapchainImage)(XrSwapchain c, const XrSwapchainImageWaitInfo* info) {
    need(c, 'c');
    CHECK(info->timeout > 0 && info->timeout <= 5'000'000'000);  // never without an end
    if (rt.dead || dies(Die::image)) return XR_ERROR_RUNTIME_FAILURE;
    return dies(Die::stall) ? XR_TIMEOUT_EXPIRED : XR_SUCCESS;
}
API(xrReleaseSwapchainImage)(XrSwapchain c, const XrSwapchainImageReleaseInfo*) {
    need(c, 'c');
    return rt.dead || dies(Die::release) ? XR_ERROR_SESSION_LOST : XR_SUCCESS;
}
API(xrEndFrame)(XrSession s, const XrFrameEndInfo* end) {
    need(s, 's');
    if (rt.dead || dies(Die::end)) return XR_ERROR_INSTANCE_LOST;
    CHECK(rt.begun && end->displayTime == rt.time);
    rt.begun = false;
    for (uint32_t i = 0; i < end->layerCount; ++i) {
        if (end->layers[i]->type != XR_TYPE_COMPOSITION_LAYER_PROJECTION) { ++rt.panels; continue; }
        const auto& p = *reinterpret_cast<const XrCompositionLayerProjection*>(end->layers[i]);
        for (int k = 0; k < 2; ++k) need(p.views[k].subImage.swapchain, 'c');
        ++rt.pairs;
    }
    rt.empty += !end->layerCount;
    // As a compositor would: every picture is taken before the next one begins.
    CHECK(rt.fence || SUCCEEDED(rt.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&rt.fence))));
    CHECK(SUCCEEDED(rt.queue->Signal(rt.fence.Get(), ++rt.count)));
    const auto start = GetTickCount64();
    while (rt.fence->GetCompletedValue() < rt.count && GetTickCount64() - start < 60000) Sleep(0);
    CHECK(rt.fence->GetCompletedValue() == rt.count && SUCCEEDED(rt.device->GetDeviceRemovedReason()));
    return XR_SUCCESS;
}
}

namespace {
using relink::Answer;
using relink::End;
using relink::Keeper;
using relink::Retry;

void rules() {
    {   // lost: after 2 s by itself, every 3 s, every 10 s after a minute; the first headset is taken
        Retry r;
        CHECK(!r.waiting() && !r.due(1'000'000));
        r.began(0);
        r.ended(End::lost, 100'000);
        CHECK(r.waiting() && r.mayJoin() && !r.due(101'999) && r.due(102'000));
        CHECK(!r.answered(Answer::none, 102'500) && !r.due(105'499) && r.due(105'500));
        CHECK(!r.answered(Answer::away, 170'000) && !r.due(179'999) && r.due(180'000));
        CHECK(r.answered(Answer::found, 180'100));
        r.began(180'200);
        CHECK(!r.waiting() && !r.due(1'000'000));
    }
    {   // left: whoever is still there does not count. Gone and back, or the player's word, does
        Retry r;
        r.began(0);
        r.ended(End::left, 50'000);
        CHECK(r.waiting() && !r.mayJoin() && r.due(52'000));
        for (uint64_t t = 52'000; t < 400'000; t += 10'000) CHECK(!r.answered(Answer::found, t));
        CHECK(!r.answered(Answer::away, 400'000) && r.mayJoin() && r.answered(Answer::found, 410'000));
        r.began(410'000);
        r.ended(End::left, 500'000);
        CHECK(!r.mayJoin());
        r.ask(500'100);
        CHECK(r.mayJoin() && r.due(500'100) && r.answered(Answer::found, 500'200));
    }
    {   // broken: never, whoever asks
        Retry r;
        r.ended(End::broken, 0);
        r.ask(10);
        CHECK(!r.waiting() && !r.due(1'000'000) && !r.answered(Answer::found, 20) && r.why() == End::broken);
    }
    {   // a connection that breaks at once is tried ever more rarely, at most once a minute; a good one forgets that
        Retry r;
        uint64_t t = 0, pause = 0;
        r.began(t);
        t += 60'000;
        for (int i = 0; i < 12; ++i) {
            r.ended(End::lost, t);
            uint64_t wait = 0;
            while (!r.due(t + wait)) wait += 100;
            CHECK(wait >= pause && wait <= 60'000 && (i || wait == 2'000));
            pause = wait;
            t += wait;
            if (i == 6) {                         // the seventh is not tried: only a runtime that was started again, or F8
                CHECK(r.waiting() && !r.mayJoin() && !r.answered(Answer::found, t) && !r.answered(Answer::found, t + 600'000));
                CHECK(!r.answered(Answer::away, t + 603'000) && r.mayJoin());
                t += 606'000;
                pause = 0;
            }
            CHECK(r.answered(Answer::found, t));
            if (i % 2) r.began(t);  // half of them get as far as a session
            t += 3'000;
        }
        CHECK(pause == 60'000);                   // five more after that one
        r.ended(End::lost, t);
        CHECK(!r.mayJoin());
        r.ask(t);
        CHECK(r.mayJoin() && r.due(t) && r.answered(Answer::found, t));
        r.began(t);
        r.ended(End::lost, t + 20'000);
        CHECK(!r.due(t + 21'999) && r.due(t + 22'000));
    }
    {   // nobody there at the start
        Retry r;
        r.ended(End::absent, 0);
        CHECK(r.waiting() && r.mayJoin() && r.due(2'000) && !r.answered(Answer::none, 2'000) && r.due(5'000));
        CHECK(r.answered(Answer::found, 5'000));
        r.ended(End::lost, 5'100);  // it answered and then refused
        CHECK(!r.due(9'000) && r.due(9'100));
    }
    {   // a stopped session: asked for the first time after five seconds, then every five
        relink::Silence s;
        int asked = 0;
        const auto there = [&] { return ++asked < 3; };
        CHECK(!s.over(1'000, there) && !s.over(5'999, there) && !asked);
        CHECK(!s.over(6'000, there) && asked == 1 && !s.over(10'999, there) && asked == 1);
        CHECK(!s.over(11'000, there) && s.over(16'000, there));
    }
}

// The add-on's present, reduced to what touches the display (addon.cpp: keepHeadset, present).
struct Game {
    ervr::Dx12Frame f;
    std::wstring mesh;
    std::filesystem::path seatFile;
    std::unique_ptr<Display> display;
    Keeper keeper;
    Seat seat{};
    std::optional<Pair> pair;
    uint64_t now = 1'000;
    bool permit = true, last = true;
    unsigned frames{}, away{}, back{};
    XrTime recentred{}, newest{};

    End make(relink::Link found = {}) {
        auto xr = std::make_unique<Display>();
        if (!xr->open(f, true, mesh, found)) return xr->ended() == End::lost ? End::absent : End::broken;
        if (!mesh.empty()) xr->simulatedSeat(seatFile);
        display = std::move(xr);
        return End::none;
    }
    Keeper::Now present() {
        ++frames;
        now += 11;
        const auto state = keeper.tend(display.get(), f, Display::wantsClock(), now, permit, [&](relink::Link found) { return make(found); });
        away += state == Keeper::Now::away;
        back += state == Keeper::Now::back;
        if (!display) return state;
        bool both = false;
        if (pair) both = display->copy(f, *pair, 0) && display->copy(f, *pair, 1);
        display->finish(both ? &*pair : nullptr, both ? nullptr : &f);
        static_cast<void>(display->pad());
        pair.reset();
        if (auto t = display->start(1)) {
            CHECK(t->time > newest);  // whatever the runtime counts from
            newest = t->time;
            if (t->recenter) { seat.recenter(); recentred = t->time; }
            Limits limits;
            limits.home = t->home;
            pair = seat.locate(t->time, {}, t->eyes, 1, limits);
            CHECK(pair);
        }
        return state;
    }
    // Frames while the headset is gone, half a second each; the look itself runs on its own thread.
    bool untilBack(unsigned most) {
        for (unsigned i = 0; i < most; ++i) {
            const auto state = present();
            if (state == Keeper::Now::back) return true;
            CHECK(state == Keeper::Now::away || state == Keeper::Now::fine);
            now += 500;
            for (int k = 0; k < 500 && keeper.asking() && i % 3; ++k) Sleep(1);
        }
        return false;
    }
    void play(unsigned n) {
        const auto before = rt.pairs;
        for (unsigned i = 0; i < n; ++i) CHECK(present() == Keeper::Now::fine);
        CHECK(rt.pairs - before + 2 >= n);
    }
};
size_t alive(char kind) {
    Lock hold(rt.lock);
    size_t n = 0;
    for (const auto& [h, k] : rt.live) n += k == kind;
    return n;
}
void clean() {
    CHECK(alive('i') == 0 && alive('s') == 0 && alive('p') == 0 && alive('a') == 0 && alive('c') == 0);
}
void whole() { CHECK(alive('i') == 1 && alive('s') == 1 && alive('c') == 3 && alive('a') == 1 && alive('p') == 3); }

void run(const std::wstring& mesh, const std::filesystem::path& dir) {
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    CHECK(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) &&
          SUCCEEDED(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))));
    D3D12_COMMAND_QUEUE_DESC q{};
    CHECK(SUCCEEDED(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue))));
    rt.device = device.Get();
    ComPtr<ID3D12Resource> buffer;
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = d.Height = 256;
    d.DepthOrArraySize = d.MipLevels = 1;
    d.SampleDesc.Count = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    CHECK(SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_PRESENT, nullptr, IID_PPV_ARGS(&buffer))));
    const ervr::Dx12Frame f{device.Get(), queue.Get(), buffer.Get(), 256, 256, DXGI_FORMAT_R8G8B8A8_UNORM};
    std::filesystem::create_directories(dir);
    ervr::LogInit((dir / L"relink.log").wstring(), ervr::LogLevel::Info);
    SetEnvironmentVariableW(L"XR_RUNTIME_JSON", L"C:\\scripted\\runtime.json");
    const auto game = [&](const std::wstring& cabin) {
        return Game{f, cabin, dir / L"AC6VR.seat.ini"};
    };

    {   part = "every place a frame can break in, twice, with the real cabin";
        auto g = game(mesh);
        CHECK(g.keeper.first(g.make(), g.now) == Keeper::Now::fine);
        const auto* same = g.display.get();
        g.play(5);
        whole();
        CHECK(g.display->cabin().ready());
        g.display->follow({});
        const bool powered = g.display->cabin().ignitionEnabled();
        const auto home = g.display->seat().position;
        CHECK(g.pair);
        const auto lens = g.display->lenses(*g.pair).turn;
        for (int round = 0; round < 2; ++round)
            for (const Die where : {Die::wait, Die::begin, Die::locate, Die::acquire, Die::image, Die::stall, Die::release, Die::end,
                                    Die::poll, Die::lossEvent, Die::instanceEvent}) {
                part = "break " + std::to_string(int(where)) + " round " + std::to_string(round);
                const auto shown = rt.pairs;
                rt.die = where;
                rt.headset = round == 0;                 // the second time nobody answers for a while
                g.present();
                g.present();
                CHECK(rt.die == Die::no);
                for (int i = 0; i < 3; ++i) g.present();
                CHECK(g.keeper.waiting() && g.display->failed() && !g.display->pad());
                if (round) {
                    CHECK(!g.untilBack(20));
                    CHECK(alive('s') == 0 && alive('c') == 0);
                    rt.headset = true;
                }
                g.recentred = 0;
                CHECK(g.untilBack(200));
                CHECK(g.display.get() == same && !g.display->failed());
                g.play(4);
                whole();
                CHECK(rt.pairs > shown && g.recentred);   // a new connection starts centred
                CHECK(g.display->cabin().ready() && g.display->cabin().ignitionEnabled() == powered);
                const auto at = g.display->seat().position;
                CHECK(at.x == home.x && at.y == home.y && at.z == home.z);
                CHECK(g.pair && g.display->lenses(*g.pair).turn == lens);   // the same lenses: nothing is made for them again
                g.now += 60'000;                          // long enough to be a good connection
            }
        CHECK(g.back == 22);
        part = "a notice is no failure";
        rt.die = Die::notice;
        g.play(5);
        rt.die = Die::no;
        part = "asked to leave";
        const auto asked = rt.creates.load();
        rt.die = Die::exitEvent;
        for (int i = 0; i < 4; ++i) g.present();
        CHECK(g.keeper.waiting() && alive('i') == 0);
        CHECK(!g.untilBack(100) && rt.creates > asked);   // still there: no
        rt.there = false;
        CHECK(!g.untilBack(20));
        rt.there = true;
        CHECK(g.untilBack(60));                           // gone and back: yes
        g.play(3);
        g.now += 60'000;
        rt.die = Die::exitEvent;
        for (int i = 0; i < 4; ++i) g.present();
        CHECK(!g.untilBack(40));
        g.permit = false;
        g.present();
        g.permit = true;                                  // F8 off and on: yes
        CHECK(g.untilBack(10));
        g.play(3);
        part = "the runtime answers and then refuses";
        g.now += 60'000;
        rt.die = Die::wait;
        rt.refuse = 3;
        g.present();
        g.present();
        const auto from = g.now;
        CHECK(g.untilBack(400) && rt.refuse == 0);
        CHECK(g.now - from > 20'000 && g.now - from < 60'000);  // 2, 4, 8, 16 s
        g.play(3);
        whole();
        g.now += 60'000;
        rt.die = Die::end;
        rt.refuseImages = true;
        g.present();
        g.present();
        CHECK(g.untilBack(400));
        g.play(3);
        whole();
        part = "it breaks at once, again and again";
        g.now += 60'000;
        unsigned tries = 0;
        for (rt.die = Die::stall;; rt.die = Die::stall, ++tries) {   // no picture ever comes back from it
            for (int i = 0; i < 3; ++i) g.present();
            CHECK(g.keeper.waiting() && g.display->failed());
            if (!g.untilBack(200)) break;
        }
        CHECK(tries == 6);                                // and then the game is left alone
        rt.die = Die::no;
        const auto before = rt.creates.load();
        g.permit = false;
        g.present();
        g.permit = true;
        CHECK(g.untilBack(10) && rt.creates > before);
        g.play(3);
        whole();
        part = "another resolution";                     // the cabin was built for the first one
        g.now += 60'000;
        rt.side = 200;
        rt.die = Die::wait;
        g.present();
        g.present();
        CHECK(g.untilBack(100));
        g.play(3);
        for (const auto& [h, size] : rt.size) if (rt.live.count(h)) CHECK(size.width == 128 || size.width == 256);
        rt.most = 96;                                     // a headset that takes less
        g.now += 60'000;
        rt.die = Die::wait;
        g.present();
        g.present();
        CHECK(g.untilBack(100));
        g.play(3);
        rt.most = 0;
        rt.side = 128;
        part = "a format the cabin cannot draw";
        g.now += 60'000;
        rt.format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        rt.die = Die::wait;
        g.present();
        g.present();
        Keeper::Now state{};
        for (int i = 0; i < 100; ++i) {
            state = g.present();
            g.now += 500;
            Sleep(1);
        }
        CHECK(state == Keeper::Now::broken && !g.keeper.waiting() && g.display->failed());
        rt.format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        clean();
    }
    clean();
    {   part = "no headset at the start";
        rt.headset = false;
        auto g = game(L"");
        CHECK(g.keeper.first(g.make(), g.now) == Keeper::Now::away && !g.display);
        CHECK(!g.untilBack(40) && !g.display);
        clean();
        rt.headset = true;
        CHECK(g.untilBack(40) && g.display);
        g.play(3);
        whole();
    }
    clean();
    {   part = "60 breaks in a row";
        auto g = game(L"");
        CHECK(g.keeper.first(g.make(), g.now) == Keeper::Now::fine);
        unsigned seed = 7;
        for (int i = 0; i < 60; ++i) {
            seed = seed * 1103515245 + 12345;
            g.play(1 + seed / 65536 % 4);
            g.now += 60'000;
            rt.die = Die(1 + seed / 262144 % 11);
            rt.headset = seed / 4096 % 3 != 0;
            for (int k = 0; k < 4; ++k) g.present();
            CHECK(g.keeper.waiting());
            if (!rt.headset) CHECK(!g.untilBack(5));
            rt.headset = true;
            CHECK(g.untilBack(200));
        }
        g.play(5);
        whole();
        CHECK(g.back == 60);
    }
    clean();
    {   part = "the game ends while a look is under way";
        for (int i = 0; i < 10; ++i) {
            auto g = game(L"");
            CHECK(g.keeper.first(g.make(), g.now) == Keeper::Now::fine);
            g.play(2);
            rt.die = Die::wait;
            g.present();
            g.present();
            g.now += 5'000;
            g.present();
            CHECK(g.keeper.busy());
            g.display.reset();
            g.keeper.close();
            CHECK(!g.keeper.busy() && !g.keeper.waiting());
        }
    }
    clean();
    {   part = "the GPU does not come to an end: the old connection stays, and no second one is tried";
        ComPtr<ID3D12Fence> gate;
        CHECK(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate))));
        auto g = game(L"");
        CHECK(g.keeper.first(g.make(), g.now) == Keeper::Now::fine);
        g.play(3);
        CHECK(SUCCEEDED(queue->Wait(gate.Get(), 1)));
        rt.die = Die::acquire;
        g.present();
        const auto asked = rt.creates.load();
        Keeper::Now state{};
        for (int i = 0; i < 100; ++i) {
            state = g.present();                          // the first one waits 20 s for the GPU
            g.now += 500;
        }
        CHECK(state == Keeper::Now::broken && !g.keeper.waiting() && g.display->failed() && !g.display->pad());
        CHECK(rt.creates == asked && alive('i') == 1 && alive('s') == 1);
        CHECK(SUCCEEDED(gate->Signal(1)));
        g.display.reset();
        Lock hold(rt.lock);
        rt.live.clear();                                  // left to the end of the program on purpose
    }
    clean();
    if (!relink::processRuns(L"vrserver.exe")) {
        part = "SteamVR was closed: nothing may start it again";
        auto g = game(L"");
        CHECK(g.keeper.first(g.make(), g.now) == Keeper::Now::fine);
        g.play(2);
        SetEnvironmentVariableW(L"XR_RUNTIME_JSON", L"S:\\x\\SteamVR\\steamxr_win64.json");
        CHECK(relink::steamRuntime());
        for (const Die where : {Die::exitEvent, Die::wait}) {
            const auto asked = rt.creates.load();
            rt.die = where;
            for (int i = 0; i < 4; ++i) g.present();
            CHECK(g.keeper.waiting() && !g.untilBack(100) && rt.creates == asked);
            g.permit = false;
            g.present();
            g.permit = true;
            CHECK(!g.untilBack(30) && rt.creates == asked);
            SetEnvironmentVariableW(L"XR_RUNTIME_JSON", L"C:\\scripted\\runtime.json");
            CHECK(g.untilBack(60));
            g.play(2);
            g.now += 60'000;
            SetEnvironmentVariableW(L"XR_RUNTIME_JSON", L"S:\\x\\SteamVR\\steamxr_win64.json");
        }
        part = "SteamVR ends while the session is stopped, and says nothing";
        SetEnvironmentVariableW(L"XR_RUNTIME_JSON", L"C:\\scripted\\runtime.json");
        const auto quiet = [&](uint64_t ms) {
            for (const auto from = GetTickCount64(); GetTickCount64() - from < ms && !g.keeper.waiting(); Sleep(20)) g.present();
            return g.keeper.waiting();
        };
        sessionEvent(XR_SESSION_STATE_STOPPING);
        CHECK(!quiet(7'000));                             // another runtime: it may be there
        sessionEvent(XR_SESSION_STATE_READY);
        for (int i = 0; i < 3; ++i) g.present();
        g.play(3);                                        // put on again: the same connection
        SetEnvironmentVariableW(L"XR_RUNTIME_JSON", L"S:\\x\\SteamVR\\steamxr_win64.json");
        sessionEvent(XR_SESSION_STATE_STOPPING);
        CHECK(!quiet(3'000) && quiet(4'000));
        SetEnvironmentVariableW(L"XR_RUNTIME_JSON", L"C:\\scripted\\runtime.json");
        CHECK(g.untilBack(60));
        g.play(2);
    } else std::cout << "vrserver.exe runs: that part was left out\n";
    clean();
    CHECK(SUCCEEDED(device->GetDeviceRemovedReason()));
    std::cout << "pairs " << rt.pairs << ", panels " << rt.panels << ", empty " << rt.empty << ", instances " << rt.creates << "\n";
}
}

int wmain(int argc, wchar_t** argv) {
    CHECK(argc == 3);
    rules();
    run(argv[1], argv[2]);
    std::cout << "xr_relink ok\n";
    return 0;
}
