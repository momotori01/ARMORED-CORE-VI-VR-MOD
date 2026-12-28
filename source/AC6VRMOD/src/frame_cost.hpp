#pragma once
// Where one frame's time goes, on the GPU and on the thread that presents. Off by default and then one branch a call.
//
//   AC6VR_FRAME_COST=1  the parts of a frame: the game's own picture, the second eye's run of it, the eyes' copies
//                       and what the cockpit draws over them, waiting. A line every five seconds, a table with every frame.
//   AC6VR_FRAME_COST=2  also the passes inside the game's picture and inside its second run, by the name of the
//                       shader that drew last (a mark at every change of the render target), and the CPU time of the
//                       game's calls on its command lists, the first recording and the second eye's. Heavier. And every
//                       submission: when it was called, when the GPU began and ended, when one of its lists was recorded again
//   AC6VR_FRAME_COST_OUT  folder of the tables, default: next to the add-on's log
//   Not said, and the session is a recorded headset check (AC6VR_HMD_RECORD=1): as 1, into the folder of that record,
//   as soon as there is one. AC6VR_FRAME_COST=0 keeps it off there too.
//
// GPU: a time stamp is written when all work before it is done. Every stamp says what the time since the stamp before
// it was spent on; the stamp in front of the game's lists says "nothing", so a GPU that waits for the CPU shows up as
// idle. The stamps around a submission are small lists recorded once and submitted with it.
// CPU: the same with the performance counter, on the presenting thread only. "game" is all the time between two
// presents, whether the game works or waits there.
// The results are read six frames later; no call waits for the GPU. docs/performance.md tells how to read them.
#include <windows.h>
#include <d3d12.h>
#include <intrin.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ac6::framecost {

enum class Gpu : uint8_t { idle, game, replay, warp, light, markers, world, monitor, cabin, pilot, sparks, eye, hud, window, other, count };
inline constexpr const char* gpuNames[] = {"idle", "game", "second eye", "warp", "cabin light", "markers", "world copy", "monitor",
                                           "cabin", "pilot", "sparks", "eye rest", "HUD", "window", "other"};
enum class Cpu : uint8_t { game, front, left, replay, right, hud, submit, after, wait, begin, tail, present, meter, count };
inline constexpr const char* cpuNames[] = {"game", "front", "left eye", "second eye", "right eye", "HUD", "submit",
                                           "after", "wait", "begin", "tail", "present", "meter"};
inline constexpr size_t gpuCount = size_t(Gpu::count), cpuCount = size_t(Cpu::count);
static_assert(std::size(gpuNames) == gpuCount && std::size(cpuNames) == cpuCount);

// What a stamp says about the time before it. pass: 0 none, else 1 + the number of a pass's name.
struct Label { Gpu part{Gpu::other}; bool second{}; uint16_t pass{}; };
struct Stamp { uint64_t tick{}; Label label; };

struct Parts {
    std::array<double, gpuCount> ms{};
    double all{};                     // first to last stamp
    unsigned odd{};                   // stamps outside the frame: from a list that was not submitted in it
    double busy() const { return all - ms[size_t(Gpu::idle)]; }
};
// frame: the submissions' stamps, in any order. passes: marks inside the game's lists, only those between them count.
// each(second eye, pass, ms) for every piece of a pass. A piece without a name goes with 0.
template <class Each>
Parts attribute(std::vector<Stamp>& frame, const std::vector<Stamp>& passes, uint64_t frequency, Each&& each) {
    Parts out;
    if (frame.empty() || !frequency) return out;
    uint64_t first = UINT64_MAX, last = 0;
    for (const auto& s : frame) { first = std::min(first, s.tick); last = std::max(last, s.tick); }
    for (const auto& s : passes)
        if (s.tick >= first && s.tick <= last) frame.push_back(s);
        else ++out.odd;
    // Of stamps with one tick the parts' own come first, as they stood: a mark never opens a submission.
    std::stable_sort(frame.begin(), frame.end(), [](const Stamp& a, const Stamp& b) { return a.tick < b.tick; });
    const double ms = 1e3 / double(frequency);
    for (size_t i = 1; i < frame.size(); ++i) {
        const double part = double(frame[i].tick - frame[i - 1].tick) * ms;
        out.ms[size_t(frame[i].label.part)] += part;
        if (frame[i].label.part == Gpu::game || frame[i].label.part == Gpu::replay)
            each(frame[i].label.part == Gpu::replay, frame[i].label.pass, part);
    }
    out.all = double(last - first) * ms;
    return out;
}

[[nodiscard]] inline double quantile(std::vector<float>& v, double p) {
    if (v.empty()) return 0;
    const auto at = v.begin() + ptrdiff_t(std::min(v.size() - 1, size_t(p * double(v.size()))));
    std::nth_element(v.begin(), at, v.end());
    return *at;
}

// Calls on the game's command lists, from every thread that records: the game's own and the copy for the second eye.
struct Calls {
    std::atomic<uint64_t> own{}, second{}, n{};   // time stamp counter, one writing thread each
};
class CallClock {
    static constexpr int most = 64;
    std::array<Calls, most> threads{};
    std::atomic<int> used{};
    std::array<uint64_t, most> seenOwn{}, seenSecond{}, seenN{};
public:
    struct Sum { double own{}, second{}, busiestOwn{}, busiestSecond{}; uint64_t n{}; };   // cycles; busiest: of the thread with the most
    void add(uint64_t own, uint64_t second) {
        static thread_local const int me = std::min(used.fetch_add(1), most - 1);
        auto& t = threads[size_t(me)];
        t.own.fetch_add(own, std::memory_order_relaxed);
        if (second) t.second.fetch_add(second, std::memory_order_relaxed);
        t.n.fetch_add(1, std::memory_order_relaxed);
    }
    // Since the last call. One thread asks.
    Sum take() {
        Sum s;
        const int n = std::min(used.load(), most);
        for (int k = 0; k < n; ++k) {
            const auto i = size_t(k);
            const auto own = threads[i].own.load(std::memory_order_relaxed), second = threads[i].second.load(std::memory_order_relaxed),
                       calls = threads[i].n.load(std::memory_order_relaxed);
            const double a = double(own - seenOwn[i]), b = double(second - seenSecond[i]);
            s.own += a; s.second += b; s.n += calls - seenN[i];
            if (a + b > s.busiestOwn + s.busiestSecond) { s.busiestOwn = a; s.busiestSecond = b; }
            seenOwn[i] = own; seenSecond[i] = second; seenN[i] = calls;
        }
        return s;
    }
};
inline CallClock calls;
inline std::atomic<int> variant{};   // what is being compared in this run, a column of the table

// One submission. Milliseconds of the same clock as Row::at.
struct Sent {
    double called{}, begin{}, end{}, again{};   // again: the first of its lists is recorded anew, 0: not within six frames
    uint32_t lists{};
    Gpu part{};
};

struct Row {
    uint32_t frame{};
    double at{}, interval{};          // ms since the start, ms since the frame before
    Parts gpu;
    std::array<float, cpuCount> cpu{};
    std::array<float, 5> lists{};     // ms: own, second, the busiest thread's own and second; then the number of calls
    uint32_t submissions{}, lost{};   // stamps that had no room
    int variant{};
    std::vector<std::pair<uint32_t, float>> passes;   // second eye << 16 | pass, ms
    std::vector<Sent> sent;           // level 2
};

// "A 4.10/5.20" = median and 95th percentile in ms, parts under 0.02 ms left out.
[[nodiscard]] inline std::string summary(const std::vector<Row>& rows) {
    std::string out;
    std::vector<float> v;
    const auto part = [&](const char* name, auto&& value, double least) {
        v.clear();
        for (const auto& r : rows) v.push_back(float(value(r)));
        const double high = quantile(v, .95), mid = quantile(v, .5);
        if (high < least) return;
        char text[96];
        snprintf(text, sizeof(text), "%s%s %.2f/%.2f", out.empty() || out.ends_with(": ") ? "" : ", ", name, mid, high);
        out += text;
    };
    out += "GPU: ";
    part("busy", [](const Row& r) { return r.gpu.busy(); }, 0);
    for (size_t i = 0; i < gpuCount; ++i) part(gpuNames[i], [i](const Row& r) { return r.gpu.ms[i]; }, .02);
    out += " | CPU: ";
    part("frame", [](const Row& r) { return r.interval; }, 0);
    for (size_t i = 0; i < cpuCount; ++i) part(cpuNames[i], [i](const Row& r) { return r.cpu[i]; }, .02);
    return out;
}

struct Request { int level{}; bool byRecord{}; };   // byRecord: nobody asked for it but the recorded check
inline Request ask() {
    wchar_t v[4]{}, r[3]{};
    const auto n = GetEnvironmentVariableW(L"AC6VR_FRAME_COST", v, 4);
    if (n) return {n == 1 && (v[0] == L'1' || v[0] == L'2') ? int(v[0] - L'0') : 0, false};
    const bool record = GetEnvironmentVariableW(L"AC6VR_HMD_RECORD", r, 3) == 1 && r[0] == L'1';
    return {record ? 1 : 0, record};
}
inline const Request& request() { static const Request asked = ask(); return asked; }
inline int requested() { return request().level; }

// The folder that hmd_record.hpp made for this process beside the log (hmd-<time>-<pid>), with a backslash. Empty: none yet.
inline std::wstring recordFolder(const std::wstring& folder, unsigned long pid) {
    WIN32_FIND_DATAW found{};
    const auto h = FindFirstFileW((folder + L"hmd-*-" + std::to_wstring(pid)).c_str(), &found);
    if (h == INVALID_HANDLE_VALUE) return {};
    std::wstring name;
    do if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) name = found.cFileName; while (FindNextFileW(h, &found));
    FindClose(h);
    return name.empty() ? name : folder + name + L"\\";
}

// How busy the PC was since the last call, in % of all its CPUs: everything, and this program alone. What else runs on the PC
// makes the presenting thread's frame longer (0.11 to 0.15 ms for each %, docs/performance.md), and no other column shows it.
class Load {
    uint64_t was[3]{};   // nothing to do, everything, this program
    static uint64_t of(const FILETIME& t) noexcept { return uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime; }
public:
    struct Share { float pc{}, own{}; };
    [[nodiscard]] static Share share(const uint64_t (&a)[3], const uint64_t (&b)[3]) noexcept {
        const double all = double(b[1] - a[1]);
        if (!a[1] || b[1] <= a[1]) return {};
        return {float(100 * std::clamp(1 - double(b[0] - a[0]) / all, 0., 1.)), float(100 * std::clamp(double(b[2] - a[2]) / all, 0., 1.))};
    }
    [[nodiscard]] Share take() noexcept {
        FILETIME idle{}, kernel{}, user{}, made{}, ended{}, k{}, u{};
        if (!GetSystemTimes(&idle, &kernel, &user) || !GetProcessTimes(GetCurrentProcess(), &made, &ended, &k, &u)) return {};
        const uint64_t now[3]{of(idle), of(kernel) + of(user), of(k) + of(u)};   // kernel has the idle time in it
        const Share s = share(was, now);
        std::copy(std::begin(now), std::end(now), was);
        return s;
    }
};

using Say = void (*)(const char* line);
inline int requestedAnchor{};   // an address in this module

// Tables and lines, away from the threads that are measured.
class Writer {
    std::mutex guard;
    std::condition_variable wake;
    std::vector<Row> waiting;
    std::vector<std::string> names;
    bool stop{}, on{};
    std::thread worker;
    Say say{};
    std::wstring base;
    long long start{};

    void run() {
        FILE* table = _wfsopen((base + L".tsv").c_str(), L"wb", _SH_DENYWR);
        if (table) {
            fprintf(table, "# start_ns=%lld level=%d\n", start, requested());   // the clock of tests/paced_runtime.cpp's tables
            fputs("frame\tat\tinterval\tgpu_all\tsubmissions\tlost\todd", table);
            for (auto* n : gpuNames) fprintf(table, "\tgpu %s", n);
            for (auto* n : cpuNames) fprintf(table, "\tcpu %s", n);
            fputs("\tcalls own\tcalls second\tcalls busiest own\tcalls busiest second\tcalls n\tvariant\tload pc\tload own", table);
            fputc('\n', table);
        }
        FILE *passes = nullptr, *submits = nullptr;
        std::vector<Row> rows, five;
        std::vector<std::string> known;
        Load load;
        Load::Share busy;
        double busyPc = 0, busyOwn = 0, looks = 0;   // of the five seconds
        ULONGLONG looked = 0;
        for (bool last = false; !last;) {
            {
                std::unique_lock lock(guard);
                wake.wait_for(lock, std::chrono::milliseconds(500), [&] { return stop; });
                last = stop;
                rows.swap(waiting);
                known.insert(known.end(), names.begin() + ptrdiff_t(known.size()), names.end());
            }
            if (const auto now = GetTickCount64(); now - looked >= 450) {
                const bool first = !std::exchange(looked, now);
                busy = load.take();
                if (!first) busyPc += busy.pc, busyOwn += busy.own, ++looks;
            }
            for (auto& r : rows) {
                if (table) {
                    fprintf(table, "%u\t%.3f\t%.3f\t%.3f\t%u\t%u\t%u", r.frame, r.at, r.interval, r.gpu.all, r.submissions, r.lost, r.gpu.odd);
                    for (const double x : r.gpu.ms) fprintf(table, "\t%.3f", x);
                    for (const float x : r.cpu) fprintf(table, "\t%.3f", x);
                    for (const float x : r.lists) fprintf(table, "\t%.3f", x);
                    fprintf(table, "\t%d\t%.1f\t%.1f", r.variant, busy.pc, busy.own);
                    fputc('\n', table);
                }
                if (!r.passes.empty()) {
                    if (!passes) {
                        passes = _wfsopen((base + L"-passes.tsv").c_str(), L"wb", _SH_DENYWR);
                        if (passes) fputs("frame\teye\tpass\tms\n", passes);
                    }
                    if (passes) for (const auto& [key, ms] : r.passes) {
                        const size_t n = key & 0xFFFF;
                        fprintf(passes, "%u\t%u\t%s\t%.4f\n", r.frame, key >> 16, n && n <= known.size() ? known[n - 1].c_str() : "-", ms);
                    }
                    r.passes = {};
                }
                if (!r.sent.empty()) {
                    if (!submits) {   // the readers of the first table leave out what has "passes" in its name
                        submits = _wfsopen((base + L"-passes-submits.tsv").c_str(), L"wb", _SH_DENYWR);
                        if (submits) fputs("frame\tn\tpart\tlists\tcalled\tbegin\tend\tagain\n", submits);
                    }
                    uint32_t n = 0;
                    if (submits) for (const auto& s : r.sent)
                        fprintf(submits, "%u\t%u\t%s\t%u\t%.4f\t%.4f\t%.4f\t%.4f\n", r.frame, n++, gpuNames[size_t(s.part)], s.lists, s.called, s.begin, s.end, s.again);
                    r.sent = {};
                }
                if (!five.empty() && r.at - five.front().at >= 5000) {
                    if (say) {
                        char text[64]{};
                        if (looks > 0) snprintf(text, sizeof(text), " | PC %.0f %%, the game %.0f %%", busyPc / looks, busyOwn / looks);
                        say((summary(five) + text).c_str());
                    }
                    five.clear();
                    busyPc = busyOwn = looks = 0;
                }
                five.push_back(std::move(r));
            }
            rows.clear();
            if (table) fflush(table);
            if (passes) fflush(passes);
            if (submits) fflush(submits);
        }
        if (table) fclose(table);
        if (passes) fclose(passes);
        if (submits) fclose(submits);
    }

public:
    void open(std::wstring path, Say line, long long startNs) {
        if (on) return;
        start = startNs;
        base = std::move(path);
        say = line;
        on = true;
        // The thread runs until the process ends: the add-on must not be unloaded under it.
        HMODULE self{};
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&requestedAnchor), &self);
        worker = std::thread([this] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            run();
        });
    }
    void add(Row&& r) {
        std::lock_guard lock(guard);
        if (waiting.size() < 20000) waiting.push_back(std::move(r));
    }
    // The number of a pass: 1 and up, 0 when there are too many.
    uint16_t name(std::string_view text) {
        std::lock_guard lock(guard);
        for (size_t i = 0; i < names.size(); ++i) if (names[i] == text) return uint16_t(i + 1);
        if (names.size() >= 60000) return 0;
        names.emplace_back(text);
        return uint16_t(names.size());
    }
    [[nodiscard]] std::string text(uint16_t n) {
        std::lock_guard lock(guard);
        return n && n <= names.size() ? names[n - 1] : "-";
    }
    void close() {
        if (!on) return;
        { std::lock_guard lock(guard); stop = true; }
        wake.notify_all();
        if (worker.joinable()) worker.join();
        on = false;
    }
    // The process ends with the writer's thread already gone (DllMain): nothing to wait for.
    ~Writer() { if (worker.joinable()) worker.detach(); }
};

// The part that this thread's own submissions belong to.
inline thread_local Gpu current = Gpu::other;
inline thread_local bool quiet = false;   // the meter's own submission
struct Scope {
    Gpu before;
    explicit Scope(Gpu part) : before(current) { current = part; }
    ~Scope() { current = before; }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
};

class Meter {
    static constexpr uint32_t frames = 6, stamps = 192, marks = 4096;
    struct Call {
        int64_t called{};
        std::atomic<int64_t> again{};
        uint32_t lists{};
        Gpu part{};
        uint16_t first{}, last{};     // its stamps
    };
    struct Slot {
        ID3D12CommandAllocator* allocator{};
        ID3D12GraphicsCommandList* resolve{};
        uint64_t fence{};
        bool pending{};
        uint32_t used{}, lost{}, submissions{};
        std::atomic<uint32_t> marked{};
        std::array<Label, stamps> labels{};
        std::array<Label, marks> passes{};
        std::array<Call, stamps / 2> sent{};
        Row row;
    };
    ID3D12CommandQueue* queue{};
    ID3D12QueryHeap* heap{};
    ID3D12Resource* back{};
    const uint64_t* ticks{};
    ID3D12Fence* fence{};
    ID3D12CommandAllocator* stampAllocator{};
    std::vector<ID3D12CommandList*> stampLists;   // slot * stamps + n
    std::array<Slot, frames> slots;
    std::atomic<int> slot{-1};                    // the frame being stamped, -1: none
    uint64_t value{}, frequency{};
    uint32_t perSlot{}, number{};
    bool tried{}, deep{};
    SRWLOCK lock = SRWLOCK_INIT;
    // CPU
    DWORD thread{};
    int64_t last{}, begun{}, started{};
    double tickMs{};
    uint64_t cyclesBegun{};
    int64_t cyclesFrom{};
    std::array<float, cpuCount> cpuNow{};
    Writer writer;
    // submissions: which list went with which, the newest last
    struct Of { const void* list; Call* call; int slot; };
    SRWLOCK sentLock = SRWLOCK_INIT;
    std::vector<Of> of;
    uint64_t gpuThen{}, cpuThen{};                // the two clocks at one moment
    // passes
    SRWLOCK namesLock = SRWLOCK_INIT;
    std::unordered_map<const void*, uint32_t> pipelines;   // the pass, with compute for a compute shader
    std::unordered_map<uint64_t, uint32_t> sizes;          // pass, width, height -> the pass with its size

    static int64_t now() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }

    bool create(ID3D12Device* device, std::wstring path, Say say) {
        perSlot = stamps + (deep ? marks : 0);
        D3D12_QUERY_HEAP_DESC q{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, frames * perSlot, 0};
        D3D12_HEAP_PROPERTIES readback{D3D12_HEAP_TYPE_READBACK};
        D3D12_RESOURCE_DESC b{D3D12_RESOURCE_DIMENSION_BUFFER, 0, uint64_t(frames) * perSlot * 8, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0},
                              D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
        const auto type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        void* mapped{};
        if (FAILED(queue->GetTimestampFrequency(&frequency)) || !frequency ||
            FAILED(device->CreateQueryHeap(&q, IID_PPV_ARGS(&heap))) ||
            FAILED(device->CreateCommittedResource(&readback, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&back))) ||
            FAILED(back->Map(0, nullptr, &mapped)) || FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))) ||
            FAILED(device->CreateCommandAllocator(type, IID_PPV_ARGS(&stampAllocator)))) return false;
        ticks = static_cast<const uint64_t*>(mapped);
        for (uint32_t i = 0; i < frames * stamps; ++i) {
            ID3D12GraphicsCommandList* l{};
            if (FAILED(device->CreateCommandList(0, type, stampAllocator, nullptr, IID_PPV_ARGS(&l)))) return false;
            stampLists.push_back(l);
            l->EndQuery(heap, D3D12_QUERY_TYPE_TIMESTAMP, i / stamps * perSlot + i % stamps);
            if (FAILED(l->Close())) return false;
        }
        for (auto& s : slots)
            if (FAILED(device->CreateCommandAllocator(type, IID_PPV_ARGS(&s.allocator))) ||
                FAILED(device->CreateCommandList(0, type, s.allocator, nullptr, IID_PPV_ARGS(&s.resolve)))) return false;
        // Every query is written once, so that a later look at one that a dropped list never wrote is allowed.
        for (uint32_t i = 0; i < frames * perSlot; ++i) slots[0].resolve->EndQuery(heap, D3D12_QUERY_TYPE_TIMESTAMP, i);
        for (auto& s : slots) if (FAILED(s.resolve->Close())) return false;
        ID3D12CommandList* first[]{slots[0].resolve};
        queue->ExecuteCommandLists(1, first);
        if (FAILED(queue->Signal(fence, ++value))) return false;
        slots[0].fence = value;
        queue->GetClockCalibration(&gpuThen, &cpuThen);
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        tickMs = 1e3 / double(f.QuadPart);
        thread = GetCurrentThreadId();
        last = begun = started = cyclesFrom = now();
        cyclesBegun = __rdtsc();
        writer.open(std::move(path), say, started / f.QuadPart * 1000000000 + started % f.QuadPart * 1000000000 / f.QuadPart);
        return true;
    }
    void collect(uint32_t n) {
        Slot& s = slots[n];
        s.pending = false;
        std::vector<Stamp> frame, passes;
        const uint64_t* t = ticks + size_t(n) * perSlot;
        for (uint32_t i = 0; i < s.used; ++i) frame.push_back({t[i], s.labels[i]});
        const uint32_t m = std::min(s.marked.load(), marks);
        for (uint32_t i = 0; i < m; ++i) passes.push_back({t[stamps + i], s.passes[i]});
        std::unordered_map<uint32_t, float> sums;
        s.row.gpu = attribute(frame, passes, frequency, [&](bool second, uint16_t pass, double ms) {
            if (deep) sums[uint32_t(second) << 16 | pass] += float(ms);
        });
        s.row.passes.assign(sums.begin(), sums.end());
        if (deep && gpuThen) {
            const auto cpu = [&](int64_t c) { return double(c - started) * tickMs; };
            const auto gpu = [&](uint64_t g) { return cpu(int64_t(cpuThen)) + double(int64_t(g - gpuThen)) * 1e3 / double(frequency); };
            for (uint32_t i = 0; i < std::min(s.submissions, uint32_t(s.sent.size())); ++i) {
                const Call& c = s.sent[i];
                const int64_t again = c.again.load();
                if (c.last > c.first) s.row.sent.push_back({cpu(c.called), gpu(t[c.first]), gpu(t[c.last]), again ? cpu(again) : 0, c.lists, c.part});
            }
        }
        s.row.submissions = s.submissions;
        s.row.lost = s.lost;
        writer.add(std::move(s.row));
        s.row = {};
    }

public:
    static constexpr uint32_t compute = 1u << 16;
    [[nodiscard]] bool passes() const { return deep; }

    // On the presenting thread, once a present, behind the last submission of the frame. The first call begins the measuring.
    void frame(ID3D12Device* device, ID3D12CommandQueue* q, const std::wstring& folder, Say say) {
        if (!requested() || (tried && !queue)) return;
        std::wstring record;
        if (!tried && request().byRecord) {
            const auto now = GetTickCount64();
            if (now < lookAgain) return;
            lookAgain = now + 1000;
            if (record = recordFolder(folder, GetCurrentProcessId()); record.empty()) return;
        }
        quiet = true;
        if (!tried) {
            tried = true;
            deep = requested() == 2;
            queue = q;
            wchar_t out[MAX_PATH]{}, name[64]{};
            const auto n = GetEnvironmentVariableW(L"AC6VR_FRAME_COST_OUT", out, MAX_PATH);
            SYSTEMTIME t{};
            GetLocalTime(&t);
            swprintf_s(name, L"frame-cost-%04u%02u%02u-%02u%02u%02u-%lu", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, GetCurrentProcessId());
            if (n && n < MAX_PATH) CreateDirectoryW(out, nullptr);
            const bool made = create(device, (n && n < MAX_PATH ? std::wstring(out) + L"\\" : record.empty() ? folder : record) + name, say);
            if (say) say(made ? "measuring" : "not available on this device");
            if (!made) queue = nullptr;
        }
        if (queue && q == queue) turn();
        quiet = false;
    }

private:
    ULONGLONG lookAgain{};   // for the folder of the record
    void turn() {
        cpu(Cpu::present);
        AcquireSRWLockExclusive(&lock);
        const int at = slot.load();
        if (at >= 0) {
            Slot& s = slots[size_t(at)];
            const uint32_t first = uint32_t(at) * perSlot, m = std::min(s.marked.load(), marks);
            bool sent = s.used && SUCCEEDED(s.allocator->Reset()) && SUCCEEDED(s.resolve->Reset(s.allocator, nullptr));
            if (sent) {
                s.resolve->ResolveQueryData(heap, D3D12_QUERY_TYPE_TIMESTAMP, first, s.used, back, uint64_t(first) * 8);
                if (m) s.resolve->ResolveQueryData(heap, D3D12_QUERY_TYPE_TIMESTAMP, first + stamps, m, back, uint64_t(first + stamps) * 8);
                sent = SUCCEEDED(s.resolve->Close());
            }
            if (sent) {
                ID3D12CommandList* l[]{s.resolve};
                queue->ExecuteCommandLists(1, l);
                sent = SUCCEEDED(queue->Signal(fence, ++value));
                s.fence = value;
            }
            const auto t = now();
            s.pending = sent;
            s.row.frame = number;
            s.row.at = double(t - started) * tickMs;
            s.row.interval = double(t - begun) * tickMs;
            s.row.cpu = cpuNow;
            s.row.variant = variant.load(std::memory_order_relaxed);
            if (deep) {
                const auto c = calls.take();
                const double ms = double(t - cyclesFrom) * tickMs / double(std::max<uint64_t>(1, __rdtsc() - cyclesBegun));
                s.row.lists = {float(c.own * ms), float(c.second * ms), float(c.busiestOwn * ms), float(c.busiestSecond * ms), float(c.n)};
            }
        }
        begun = now();
        cpuNow = {};
        ++number;
        const int next = int(number % frames);
        Slot& s = slots[size_t(next)];
        const bool free = fence->GetCompletedValue() >= s.fence;
        if (free && s.pending) collect(uint32_t(next));
        if (free) {
            s.used = s.lost = s.submissions = 0;
            s.marked = 0;
            if (deep) {
                AcquireSRWLockExclusive(&sentLock);
                std::erase_if(of, [&](const Of& x) { return x.slot == next; });
                ReleaseSRWLockExclusive(&sentLock);
                if (number % 512 == 0) queue->GetClockCalibration(&gpuThen, &cpuThen);
            }
        }
        slot.store(free ? next : -1);
        ReleaseSRWLockExclusive(&lock);
        cpu(Cpu::meter);
    }
    // Under the lock. The list that writes the next stamp, or null when the frame is full.
    ID3D12CommandList* stamp(Slot& s, int at, Label label) {
        if (s.used >= stamps) { ++s.lost; return nullptr; }
        s.labels[s.used] = label;
        return stampLists[size_t(at) * stamps + s.used++];
    }

public:
    template <class Execute>
    void submit(Execute execute, ID3D12CommandQueue* q, UINT n, ID3D12CommandList* const* lists, Gpu part) {
        if (!queue || q != queue || quiet || !n || !lists || slot.load(std::memory_order_relaxed) < 0) { execute(q, n, lists); return; }
        AcquireSRWLockExclusive(&lock);
        const int at = slot.load();
        if (at < 0 || slots[size_t(at)].used + 2 > stamps) {
            if (at >= 0) ++slots[size_t(at)].lost;
            ReleaseSRWLockExclusive(&lock);
            execute(q, n, lists);
            return;
        }
        Slot& s = slots[size_t(at)];
        Call* call = deep && s.submissions < s.sent.size() ? &s.sent[s.submissions] : nullptr;
        ++s.submissions;
        static std::vector<ID3D12CommandList*> all;   // under the lock
        all.clear();
        if (call) {
            call->called = now();
            call->again = 0;
            call->lists = n;
            call->part = part;
            call->first = uint16_t(s.used);
            call->last = 0;
            AcquireSRWLockExclusive(&sentLock);
            for (UINT i = 0; i < n; ++i) of.push_back({lists[i], call, at});
            ReleaseSRWLockExclusive(&sentLock);
        }
        all.push_back(stamp(s, at, {Gpu::idle, false, 0}));
        all.insert(all.end(), lists, lists + n);
        if (call) call->last = uint16_t(s.used);
        all.push_back(stamp(s, at, {part, part == Gpu::replay, 0}));
        execute(q, UINT(all.size()), all.data());
        ReleaseSRWLockExclusive(&lock);
    }
    // Level 2, any thread: this list is being recorded anew. From here on its last submission could not have waited any longer.
    void again(const void* list) {
        AcquireSRWLockShared(&sentLock);
        for (auto i = of.rbegin(); i != of.rend(); ++i) {
            if (i->list != list) continue;
            int64_t none = 0;
            i->call->again.compare_exchange_strong(none, now());
            break;
        }
        ReleaseSRWLockShared(&sentLock);
    }
    // Inside a list that is submitted before this present ends, on the presenting thread.
    void mark(ID3D12GraphicsCommandList* list, Gpu part) {
        if (!queue) return;
        AcquireSRWLockExclusive(&lock);
        if (const int at = slot.load(); at >= 0) {
            Slot& s = slots[size_t(at)];
            if (s.used < stamps) {
                s.labels[s.used] = {part, false, 0};
                list->EndQuery(heap, D3D12_QUERY_TYPE_TIMESTAMP, uint32_t(at) * perSlot + s.used++);
            } else ++s.lost;
        }
        ReleaseSRWLockExclusive(&lock);
    }
    // Inside a list of the game or its copy, on any recording thread: what was drawn so far belongs to this pass.
    // write: the list's EndQuery as it was before the hooks.
    template <class Write>
    void pass(Write write, ID3D12GraphicsCommandList* list, bool second, uint16_t name) {
        const int at = slot.load(std::memory_order_acquire);
        if (at < 0 || !deep) return;
        Slot& s = slots[size_t(at)];
        const uint32_t n = s.marked.fetch_add(1);
        if (n >= marks) return;
        s.passes[n] = {second ? Gpu::replay : Gpu::game, second, name};
        write(list, heap, D3D12_QUERY_TYPE_TIMESTAMP, uint32_t(at) * perSlot + stamps + n);
    }
    // A pipeline the game made and its pixel or compute shader's name.
    void pipeline(const void* p, std::string_view name, bool isCompute) {
        if (!p || requested() != 2) return;
        const uint32_t n = writer.name(name.empty() ? std::string_view("(no name)") : name);
        AcquireSRWLockExclusive(&namesLock);
        pipelines[p] = n | (isCompute ? compute : 0);
        ReleaseSRWLockExclusive(&namesLock);
    }
    [[nodiscard]] uint32_t nameOf(const void* p) {
        if (!deep) return 0;
        AcquireSRWLockShared(&namesLock);
        const auto i = pipelines.find(p);
        const uint32_t n = i == pipelines.end() ? 0 : i->second;
        ReleaseSRWLockShared(&namesLock);
        return n;
    }
    // The same pass on a picture of this size: "Lights 1280x720".
    [[nodiscard]] uint16_t sized(uint32_t name, uint16_t width, uint16_t height) {
        if (!width || (name & compute)) return uint16_t(name);
        const uint64_t key = uint64_t(name) << 32 | uint32_t(width) << 16 | height;
        AcquireSRWLockShared(&namesLock);
        const auto i = sizes.find(key);
        uint32_t n = i == sizes.end() ? 0 : i->second;
        ReleaseSRWLockShared(&namesLock);
        if (n) return uint16_t(n);
        n = writer.name(writer.text(uint16_t(name)) + " " + std::to_string(width) + "x" + std::to_string(height));
        AcquireSRWLockExclusive(&namesLock);
        sizes[key] = n;
        ReleaseSRWLockExclusive(&namesLock);
        return uint16_t(n);
    }
    void cpu(Cpu part) {
        if (!queue || GetCurrentThreadId() != thread) return;
        const auto t = now();
        cpuNow[size_t(part)] += float(double(t - last) * tickMs);
        last = t;
    }
    void close() { writer.close(); }
};
inline Meter meter;

// The calls that stand in the frame's path.
template <class Execute>
inline void submit(Execute execute, ID3D12CommandQueue* q, UINT n, ID3D12CommandList* const* lists, Gpu part) {
    if (requested()) meter.submit(execute, q, n, lists, part);
    else execute(q, n, lists);
}
inline void mark(ID3D12GraphicsCommandList* list, Gpu part) { if (requested()) meter.mark(list, part); }
inline void cpu(Cpu part) { if (requested()) meter.cpu(part); }

// One recording of a game's list: the pipeline bound now, for the passes' names.
struct List {
    uint32_t name{};
    bool drew{};
    uint16_t width{}, height{};   // the first viewport
};
inline void viewport(List& state, UINT n, const D3D12_VIEWPORT* v) {
    const auto whole = [](float x) { return uint16_t(x > 0 && x < 65535 ? x : 0); };
    if (n && v) { state.width = whole(v->Width); state.height = whole(v->Height); }
}
// Before a call that ends a pass: a new target, the end of the list.
template <class Write>
inline void pass(Write write, List& state, ID3D12GraphicsCommandList* game, ID3D12GraphicsCommandList* second) {
    if (!state.drew) return;
    const uint16_t name = meter.sized(state.name, state.width, state.height);
    meter.pass(write, game, false, name);
    if (second) meter.pass(write, second, true, name);
    state.drew = false;
}
// Before a new pipeline: a compute shader of another name ends a pass too, no target changes there.
template <class Write>
inline void bind(Write write, List& state, ID3D12GraphicsCommandList* game, ID3D12GraphicsCommandList* second, const void* pipeline) {
    const uint32_t name = meter.nameOf(pipeline);
    if (name != state.name && ((name | state.name) & Meter::compute)) pass(write, state, game, second);
    state.name = name;
}

} // namespace ac6::framecost
