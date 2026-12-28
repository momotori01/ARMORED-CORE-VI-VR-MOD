#pragma once
// A core of its own for the thread that presents (AC6VR_PRESENT_CORE, off unless asked).
//
// That thread runs the game's frame and the MOD's part of the present, and is busy for 13.4 of the 16.4 ms of a fight's
// frame (2026-12-23, fight-2). The game's eleven recording threads and other programs run beside it, some on the other
// half of the same core. Here one fast core is kept for it: the other threads of this process get every CPU but that
// one. CPU sets are a wish, not a mask: a thread the game tied down itself stays where the game put it, other programs
// are not bound, and undo() gives everything back.
//
// Unmeasured. Measure with "1a": three seconds with, three without, in one run.
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <vector>

namespace ac6::presentcore {

struct Cpu {
    ULONG id{};           // what the CPU set calls take
    uint8_t core{};       // both halves of a core share it
    uint8_t speed{};      // efficiency class: the higher, the faster
    uint8_t cache{};      // last level cache
    uint16_t group{};
    bool taken{};         // of another program, or parked for good
};
struct Choice {
    std::vector<ULONG> own, others;   // CPU set ids
    explicit operator bool() const { return !own.empty(); }
};

// The last of the fast cores: the game ties its loading threads to the first CPUs. Only among those that share the first
// one's cache: the recording threads work on the same data. None on a PC with few of them, where the recording threads
// would miss it more than the presenting thread gains.
[[nodiscard]] inline Choice choose(const std::vector<Cpu>& all, size_t leastFast = 6) {
    uint8_t best = 0;
    for (const Cpu& c : all) if (!c.taken) best = std::max(best, c.speed);
    std::vector<std::pair<uint16_t, uint8_t>> fast;
    const Cpu* first = nullptr;
    for (const Cpu& c : all)
        if (!c.taken && c.speed == best && (first || (first = &c)) && c.group == first->group && c.cache == first->cache && std::find(fast.begin(), fast.end(), std::pair{c.group, c.core}) == fast.end())
            fast.push_back({c.group, c.core});
    if (fast.size() < leastFast) return {};
    const auto last = *std::max_element(fast.begin(), fast.end());
    Choice r;
    for (const Cpu& c : all) {
        if (c.taken) continue;
        (std::pair{c.group, c.core} == last ? r.own : r.others).push_back(c.id);
    }
    if (r.others.empty()) return {};
    return r;
}

[[nodiscard]] inline std::vector<Cpu> read() {
    std::vector<Cpu> out;
    ULONG bytes = 0;
    GetSystemCpuSetInformation(nullptr, 0, &bytes, GetCurrentProcess(), 0);
    std::vector<uint8_t> raw(bytes);
    if (!bytes || !GetSystemCpuSetInformation(reinterpret_cast<SYSTEM_CPU_SET_INFORMATION*>(raw.data()), bytes, &bytes, GetCurrentProcess(), 0)) return out;
    for (size_t at = 0; at + sizeof(SYSTEM_CPU_SET_INFORMATION) <= bytes;) {
        const auto& x = *reinterpret_cast<const SYSTEM_CPU_SET_INFORMATION*>(raw.data() + at);
        if (!x.Size) break;
        if (x.Type == CpuSetInformation)
            out.push_back({x.CpuSet.Id, x.CpuSet.CoreIndex, x.CpuSet.EfficiencyClass, x.CpuSet.LastLevelCacheIndex, x.CpuSet.Group,
                           (x.CpuSet.Allocated && !x.CpuSet.AllocatedToTargetProcess) != 0});
        at += x.Size;
    }
    return out;
}

// All on the presenting thread.
class Keeper {
    Choice choice;
    bool asked{}, on{};
    DWORD thread{};
public:
    [[nodiscard]] bool active() const { return on; }
    [[nodiscard]] const Choice& cores() const { return choice; }
    // want: now. True when something changed.
    bool step(bool want) {
        if (want == on && (!on || thread == GetCurrentThreadId())) return false;
        if (!want) return undo();
        if (!asked) { asked = true; choice = choose(read()); }
        if (!choice) return false;
        if (on) undo();   // the game presents from another thread now
        thread = GetCurrentThreadId();
        if (!SetThreadSelectedCpuSets(GetCurrentThread(), choice.own.data(), ULONG(choice.own.size()))) return false;
        if (!SetProcessDefaultCpuSets(GetCurrentProcess(), choice.others.data(), ULONG(choice.others.size()))) {
            SetThreadSelectedCpuSets(GetCurrentThread(), nullptr, 0);
            return false;
        }
        return on = true;
    }
    bool undo() {
        if (!on) return false;
        on = false;
        SetProcessDefaultCpuSets(GetCurrentProcess(), nullptr, 0);
        if (HANDLE h = OpenThread(THREAD_SET_LIMITED_INFORMATION, FALSE, thread)) {
            SetThreadSelectedCpuSets(h, nullptr, 0);
            CloseHandle(h);
        }
        return true;
    }
    Keeper() = default;
    Keeper(const Keeper&) = delete;
    Keeper& operator=(const Keeper&) = delete;
    ~Keeper() { undo(); }
};

} // namespace ac6::presentcore
