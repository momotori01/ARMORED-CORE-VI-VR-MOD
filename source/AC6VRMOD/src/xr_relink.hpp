#pragma once
// A headset that went away comes back without a restart of the game.
//
// Until 41s the first failed OpenXR call was the end: the game went on in its window and the headset stayed black
// until the next start (build/tmp/ws-audit/findings.md, 1 and 2). Now Display drops the whole connection (session and
// instance, Display::disconnect), the game goes on in its window, and a new one is made as soon as a headset answers.
//
// Rules, from the OpenXR specification and the way SteamVR behaves:
//   lost    the connection broke (cable, radio, crash of the runtime, a stalled compositor): look again by itself.
//   left    the runtime asked us to leave (XR_SESSION_STATE_EXITING, "should not automatically restart"): only after the
//           runtime itself was gone and came back, or when the player asks (F8 off and on).
//   absent  no headset answered when the game started: look again by itself.
//           The same after six connections in a row that broke within seconds (Retry::tired): every try stops the game
//           for a moment, and the seventh is no better.
//   broken  not the headset's doing and no better the next time (another GPU, no common picture format, an old
//           connection that could not be closed: the loader takes one instance at a time): never.
// xrCreateInstance starts SteamVR when it is not running. Somebody who closed it does not want that: for SteamVR nothing
// is asked while vrserver.exe is not there. The instance is dropped at once, because SteamVR ends the programs that are
// still connected when it closes.
//
// AC6VR_RELINK=0 (addon.cpp): a broken connection stays broken, as before.
//
// Retry   when to look, pure arithmetic (tests/xr_relink.cpp)
// Probe   one look on a thread of its own: the runtime may take seconds, the game must not notice
// Keeper  both together, for the thread that draws
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ac6::relink {

enum class End : uint8_t { none, lost, left, absent, broken };
[[nodiscard]] constexpr const char* name(End e) noexcept {
    switch (e) {
    case End::none: return "none";
    case End::lost: return "lost";
    case End::left: return "asked to leave";
    case End::absent: return "no headset yet";
    case End::broken: return "cannot be used";
    }
    return "?";
}
// away: the runtime is not running. none: it is, without a headset. found: a headset answered.
enum class Answer : uint8_t { away, none, found };

// Milliseconds of one steady clock (GetTickCount64).
class Retry {
public:
    static constexpr uint64_t first = 2'000;       // a runtime that is closing is not asked again at once
    static constexpr uint64_t every = 3'000;       // while nobody answers
    static constexpr uint64_t later = 10'000;      // after a minute of that
    static constexpr uint64_t brief = 10'000;      // a connection shorter than this counts as a failed try
    static constexpr uint64_t longest = 60'000;
    static constexpr unsigned tired = 6;           // failed tries in a row

    void ended(End why, uint64_t now) noexcept {
        // Broken connections in a row within seconds: each new one costs the game a moment, so ever more rarely, and
        // after `tired` of them no more by itself.
        const bool wasShort = joined_ && now - began_ < brief;
        short_ = why == End::lost && (wasShort || !joined_) && tried_ ? std::min(short_ + 1, tired) : 0;
        if (short_ == tired) why = End::left;
        joined_ = false;
        why_ = why;
        gone_ = false;
        since_ = now;
        at_ = now + std::min(first << short_, longest);
    }
    // A connection stands.
    void began(uint64_t now) noexcept {
        joined_ = tried_ = true;
        began_ = now;
        why_ = End::none;
    }
    // The player wants the headset: also after "left", and without the pause.
    void ask(uint64_t now) noexcept {
        if (!waiting()) return;
        gone_ = true;
        short_ = 0;
        since_ = now;
        at_ = now;
    }
    [[nodiscard]] bool waiting() const noexcept { return why_ != End::none && why_ != End::broken; }
    [[nodiscard]] End why() const noexcept { return why_; }
    [[nodiscard]] bool due(uint64_t now) const noexcept { return waiting() && now >= at_; }
    // After "left" the runtime has to be seen gone before a headset counts.
    [[nodiscard]] bool mayJoin() const noexcept { return why_ != End::left || gone_; }
    // True: this headset is taken. A failure to connect to it comes back as ended(lost).
    [[nodiscard]] bool answered(Answer a, uint64_t now) noexcept {
        if (!waiting()) return false;
        if (a == Answer::found && mayJoin()) {
            tried_ = true;
            return true;
        }
        if (a != Answer::found) {
            gone_ = true;
            if (why_ == End::left) short_ = 0;     // a runtime that was started again gets all its tries
        }
        at_ = now + (now - since_ < 60'000 ? every : later);
        return false;
    }
private:
    End why_{End::none};
    uint64_t at_{}, since_{}, began_{};
    unsigned short_{};
    bool gone_{}, joined_{}, tried_{};
};

// While a session is stopped (nobody has the headset on) nothing is asked of the runtime but its news, and one that is
// gone may answer "none" for ever. Called while it is stopped, made new when it runs. True: `there` says it is gone.
class Silence {
public:
    static constexpr uint64_t every = 5'000;
    template<class There> [[nodiscard]] bool over(uint64_t now, There&& there) {
        if (!asked_) asked_ = now;
        if (now - asked_ < every) return false;
        asked_ = now;
        return !there();
    }
private:
    uint64_t asked_{};
};

}  // namespace ac6::relink

#if defined(XR_USE_GRAPHICS_API_D3D12)
#include <process.h>
#include <tlhelp32.h>
#include "log.h"
#include "frame_layer.hpp"

namespace ac6::relink {

// An instance and the headset it answered for. `clock`: it has the clock conversion: AC6VR_PACED needs it, and a push is felt and heard by it (picture_time.hpp).
struct Link {
    XrInstance instance{};
    XrSystemId system{};
    bool clock{};
    bool presence{};   // tells whether somebody has it on (voice_worn.hpp)
    bool masks{};   // tells what its lenses hide: nobody sees it in the window either (window_mirror.hpp, unseen_rate.hpp)
    void drop() noexcept {
        if (instance) xrDestroyInstance(instance);
        *this = {};
    }
};
inline constexpr const char* clockExtension = "XR_KHR_win32_convert_performance_counter_time";

[[nodiscard]] inline bool steamRuntime();

// Any thread. Leaves nothing behind unless it succeeds; `op` names the call that did not.
[[nodiscard]] inline XrResult reach(bool wantClock, Link& out, const char*& op) {
    out = {};
    const char* extensions[4]{XR_KHR_D3D12_ENABLE_EXTENSION_NAME, clockExtension};
#ifndef AC6VR_SIMULATED_XR  // the scripted runtimes of the tests have no list
    const bool wantMasks = true;
    {
        uint32_t n = 0;
        std::vector<XrExtensionProperties> known;
        if (XR_SUCCEEDED(xrEnumerateInstanceExtensionProperties(nullptr, 0, &n, nullptr))) {
            known.resize(n, {XR_TYPE_EXTENSION_PROPERTIES});
            if (XR_FAILED(xrEnumerateInstanceExtensionProperties(nullptr, n, &n, known.data()))) known.clear();
        }
        const auto has = [&](const char* name) { return std::any_of(known.begin(), known.end(), [&](const auto& e) { return !strcmp(e.extensionName, name); }); };
        out.clock = has(clockExtension);
        out.masks = wantMasks && has(XR_KHR_VISIBILITY_MASK_EXTENSION_NAME);
        if (out.masks) extensions[out.clock ? 2 : 1] = XR_KHR_VISIBILITY_MASK_EXTENSION_NAME;
        out.presence = has(XR_EXT_USER_PRESENCE_EXTENSION_NAME);
        if (out.presence) extensions[1u + out.clock + out.masks] = XR_EXT_USER_PRESENCE_EXTENSION_NAME;
    }
#else
    static_cast<void>(wantClock);
#endif
    XrInstanceCreateInfo info{XR_TYPE_INSTANCE_CREATE_INFO};
    strcpy_s(info.applicationInfo.applicationName, "AC6VR");
    info.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
    info.enabledExtensionCount = 1u + out.clock + out.masks + out.presence;
    info.enabledExtensionNames = extensions;
    op = "xrCreateInstance";
    HMODULE self{};
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&steamRuntime), &self);
    // AC6VR_OFXR: with the layer that makes pictures in between. Not beside the loop of AC6VR_PACED, which this headset will get.
    XrResult r = framelayer::with(self, [&] { return xrCreateInstance(&info, &out.instance); }, wantClock && out.clock);
    if (const char* news = framelayer::news()) LOGI("Pictures in between (OFXR): %s", news);
    if (XR_FAILED(r)) {
        out = {};
        return r;
    }
    XrSystemGetInfo wanted{XR_TYPE_SYSTEM_GET_INFO};
    wanted.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    op = "xrGetSystem";
    r = xrGetSystem(out.instance, &wanted, &out.system);
    if (XR_FAILED(r)) {
        out.drop();
        return r;
    }
#ifndef AC6VR_SIMULATED_XR
    if (out.presence) {   // the runtime knows the question; does this headset have the sensor?
        XrSystemUserPresencePropertiesEXT sensor{XR_TYPE_SYSTEM_USER_PRESENCE_PROPERTIES_EXT};
        XrSystemProperties all{XR_TYPE_SYSTEM_PROPERTIES, &sensor};
        out.presence = XR_SUCCEEDED(xrGetSystemProperties(out.instance, out.system, &all)) && sensor.supportsUserPresence;
    }
#endif
    return r;
}

// Is the runtime this program would get SteamVR's?
[[nodiscard]] inline bool steamRuntime() {
    wchar_t path[1024]{};
    const auto n = GetEnvironmentVariableW(L"XR_RUNTIME_JSON", path, DWORD(std::size(path)));
    if (n >= std::size(path)) return false;
    if (!n) {
        DWORD bytes = sizeof(path);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Khronos\\OpenXR\\1", L"ActiveRuntime", RRF_RT_REG_SZ, nullptr, path, &bytes))
            return false;
    }
    std::wstring text = path;
    std::transform(text.begin(), text.end(), text.begin(), [](wchar_t c) { return wchar_t(towlower(c)); });
    return text.find(L"steamxr") != text.npos || text.find(L"steamvr") != text.npos;
}
[[nodiscard]] inline bool processRuns(const wchar_t* exe) {
    const auto all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (all == INVALID_HANDLE_VALUE) return true;  // cannot tell
    PROCESSENTRY32W p{sizeof(p)};
    bool found = false;
    for (auto more = Process32FirstW(all, &p); more && !found; more = Process32NextW(all, &p)) found = !_wcsicmp(p.szExeFile, exe);
    CloseHandle(all);
    return found;
}
// Only of SteamVR it is known by which program it is there.
[[nodiscard]] inline bool runtimeThere() { return !steamRuntime() || processRuns(L"vrserver.exe"); }

class Probe {
    enum : int { looking, ready, dropped };
    struct Look {
        std::atomic<int> state{looking};
        bool wantClock{}, joining{};
        HMODULE self{};
        Link link{};
        Answer answer{Answer::none};
        XrResult result{XR_SUCCESS};
        const char* op = "";
    };
    std::shared_ptr<Look> look_;
    HANDLE thread_{};

    static void run(Look& l) {
        if (!runtimeThere()) l.answer = Answer::away;
        else if (!l.joining && steamRuntime()) l.answer = Answer::found;  // still there: leave it alone
        else {
            l.result = reach(l.wantClock, l.link, l.op);
            l.answer = XR_SUCCEEDED(l.result) ? Answer::found : Answer::none;
        }
        if (l.state.exchange(ready) == dropped) l.link.drop();
    }
    static unsigned __stdcall main(void* argument) {
        HMODULE self{};
        {
            const std::unique_ptr<std::shared_ptr<Look>> look(static_cast<std::shared_ptr<Look>*>(argument));
            self = (*look)->self;
            run(**look);
        }
        // This code stays loaded until here, whatever became of the add-on.
        if (self) FreeLibraryAndExitThread(self, 0);
        return 0;
    }
public:
    Probe() = default;
    Probe(const Probe&) = delete;
    Probe& operator=(const Probe&) = delete;
    ~Probe() { drop(); }
    [[nodiscard]] bool busy() const noexcept { return look_ != nullptr; }         // an answer has not been taken yet
    [[nodiscard]] bool asking() const noexcept { return look_ && look_->state.load() == looking; }
    // joining: false = only whether the runtime is still there, where that can be seen without connecting to it.
    bool start(bool wantClock, bool joining) {
        if (busy()) return false;
        auto look = std::make_shared<Look>();
        look->wantClock = wantClock;
        look->joining = joining;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&Probe::main), &look->self);
        auto argument = std::make_unique<std::shared_ptr<Look>>(look);
        thread_ = reinterpret_cast<HANDLE>(_beginthreadex(nullptr, 0, &Probe::main, argument.get(), 0, nullptr));
        if (!thread_) {
            if (look->self) FreeLibrary(look->self);
            return false;
        }
        argument.release();
        look_ = std::move(look);
        return true;
    }
    struct Result { Answer answer{}; Link link{}; XrResult result{}; const char* op = ""; };
    [[nodiscard]] std::optional<Result> take() {
        if (!look_ || look_->state.load() != ready) return {};
        Result out{look_->answer, look_->link, look_->result, look_->op};
        look_->link = {};
        close();
        return out;
    }
    // Nobody wants the answer any more: whichever side is last closes the instance. Waits a moment, never for long.
    void drop() {
        if (!look_) return;
        WaitForSingleObject(thread_, 1500);
        if (look_->state.exchange(dropped) == ready) look_->link.drop();
        close();
    }
private:
    void close() {
        if (thread_) CloseHandle(thread_);
        thread_ = nullptr;
        look_.reset();
    }
};

// The thread that draws, once a frame, before anything asks the display.
class Keeper {
public:
    // fine: in use. away: looked for (or waited for, after "left"). back: connected in this call. broken: given up.
    enum class Now : uint8_t { fine, away, back, broken };

    // The first connection of the program; what open() below returned for it.
    Now first(End result, uint64_t now) {
        if (result == End::none) {
            retry_.began(now);
            return Now::fine;
        }
        ended(result, now);
        return waiting() ? Now::away : Now::broken;
    }
    // `display`: null until a headset answered for the first time; open(Link) makes it then and returns End::none.
    // `permit`: the launcher's F8. Off and on again is the player's own "look again".
    template<class Display, class Frame, class Open>
    Now tend(Display* display, const Frame& frame, bool wantClock, uint64_t now, bool permit, Open&& open) {
        if (display && !display->failed()) {
            permitted_ = true;
            return Now::fine;
        }
        if (retry_.why() == End::broken) return Now::broken;
        if (!waiting()) {
            if (!display) return Now::broken;  // first() was not called: nothing to look for
            drop(*display, now);
        }
        if (permit && !permitted_) retry_.ask(now);
        permitted_ = permit;
        if (const auto found = step(now, wantClock)) {
            if (!display) {
                if (const auto why = open(*found); why != End::none) ended(why, now);
            } else if (!display->connect(frame, *found)) drop(*display, now);
            if (!waiting() && retry_.why() == End::broken) return Now::broken;
            if (!connecting_) return Now::away;
            connecting_ = false;
            retry_.began(now);
            LOGI("Headset connection: back after %.1f s, look %u", double(now - since_) * 1e-3, looks_);
            return Now::back;
        }
        return waiting() ? Now::away : Now::broken;
    }
    [[nodiscard]] bool waiting() const noexcept { return retry_.waiting(); }
    [[nodiscard]] bool busy() const noexcept { return probe_.busy(); }
    [[nodiscard]] bool asking() const noexcept { return probe_.asking(); }
    void close() {
        probe_.drop();
        retry_ = {};
    }
private:
    template<class Display> void drop(Display& display, uint64_t now) {
        display.disconnect();
        const auto why = display.ended();  // broken if the old connection could not be closed
        ended(why == End::none ? End::lost : why, now);
    }
    void ended(End why, uint64_t now) {
        connecting_ = false;
        probe_.drop();
        retry_.ended(why, now);
        const bool tired = why == End::lost && retry_.why() == End::left;
        LOGW("Headset connection: %s%s", tired ? "broke at once, again and again" : name(why), !retry_.waiting() ? "" :
             retry_.why() == End::left ? ", waits for the runtime to come back or for F8" : ", looking for it");
        since_ = now;
        looks_ = 0;
        told_ = XR_SUCCESS;
    }
    // A headset that answered, to be connected to now. Its instance belongs to the caller.
    [[nodiscard]] std::optional<Link> step(uint64_t now, bool wantClock) {
        if (auto r = probe_.take()) {
            if (r->result != told_ && XR_FAILED(r->result)) LOGI("Headset connection: %s result=%d", r->op, int(r->result));
            told_ = r->result;
            if (retry_.answered(r->answer, now) && r->link.instance) {
                connecting_ = true;
                return r->link;
            }
            r->link.drop();
        }
        if (!probe_.busy() && retry_.due(now) && probe_.start(wantClock, retry_.mayJoin())) {
            ++looks_;
            asked_ = now;
        }
        if (asked_ && probe_.asking() && now - asked_ > 30'000) {
            asked_ = 0;                            // once a look
            LOGW("Headset connection: the runtime has not answered look %u for 30 s", looks_);
        }
        return {};
    }
    Retry retry_;
    Probe probe_;
    uint64_t since_{}, asked_{};
    unsigned looks_{};
    XrResult told_{XR_SUCCESS};
    bool permitted_{}, connecting_{};
};

}  // namespace ac6::relink
#endif
