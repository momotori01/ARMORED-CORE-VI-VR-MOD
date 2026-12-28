#pragma once
// For measurements: what the picture waited for when a frame takes far too long (docs/performance.md, "0.1 to 0.6 seconds").
// AC6VR_STALL_LOG=1 keeps the last few thousand submissions, signals and waits of all queues in memory and writes those of a
// frame that took longer than 60 ms into the log. Nothing is changed for the game. Off, it costs one read of a flag.
//
// Two kinds of long frames are told apart by it:
//   the game's queue waits on the graphics card for a fence of another queue (the loading of a place's things), or
//   a thread of the game waits for a signal that the second eye's drawing holds back until the present (build/ac6_replay.cpp,
//   HkSignal). That one would be the add-on's doing: SignalWatchdog lets go after 60 ms.
#include <d3d12.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "light_level.hpp"

namespace ac6::stall {
enum class Kind : uint8_t { submit, signal, held, released, wait, cpuWait };
inline constexpr const char* kindNames[] = {"submits", "signals", "signal held back", "held signals let go", "waits for", "a thread waits for"};
struct Note {
    long long at{};                 // counts of the performance counter
    const void *queue{}, *fence{};
    uint64_t value{}, done{};       // done: what the fence had reached then
    uint32_t thread{};
    Kind kind{};
    bool ours{}, main{};            // main: the queue that presents
};
[[nodiscard]] inline bool on() {
    static const bool is = light::own(L"AC6VR_STALL_LOG", 1).value == 1;
    return is;
}
[[nodiscard]] inline long long now() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
[[nodiscard]] inline double ms(long long counts) {
    static const double f = [] { LARGE_INTEGER t; QueryPerformanceFrequency(&t); return 1e3 / double(t.QuadPart); }();
    return double(counts) * f;
}

// The lines for one frame, oldest first. Submissions and signals of one queue that follow each other become one line.
[[nodiscard]] inline std::vector<std::string> tell(const std::vector<Note>& notes, long long from, double millisecond, size_t most = 70) {
    std::vector<std::string> lines;
    char s[256];
    for (size_t i = 0; i < notes.size();) {
        const Note& n = notes[i];
        size_t end = i + 1;
        const auto plain = [](const Note& x) { return x.kind == Kind::submit || x.kind == Kind::signal; };
        if (plain(n)) while (end < notes.size() && plain(notes[end]) && notes[end].queue == n.queue && notes[end].ours == n.ours) ++end;
        const Note& z = notes[end - 1];
        const char* whose = n.kind == Kind::cpuWait ? "" : n.main ? "main queue " : "other queue ";
        if (end - i > 1) {
            size_t submits = 0;
            for (size_t k = i; k < end; ++k) submits += notes[k].kind == Kind::submit;
            snprintf(s, sizeof(s), "%+9.2f to %.2f ms %s%s%p: %zu submissions, %zu signals, the last %p = %llu", double(n.at - from) * millisecond,
                     double(z.at - from) * millisecond, n.ours ? "(ours) " : "", whose, n.queue, submits, end - i - submits, z.fence, static_cast<unsigned long long>(z.value));
        } else if (n.kind == Kind::submit) {
            snprintf(s, sizeof(s), "%+9.2f ms %s%s%p submits", double(n.at - from) * millisecond, n.ours ? "(ours) " : "", whose, n.queue);
        } else {
            snprintf(s, sizeof(s), "%+9.2f ms %s%s%p %s %p = %llu, reached %llu, thread %u", double(n.at - from) * millisecond, n.ours ? "(ours) " : "", whose,
                     n.queue, kindNames[size_t(n.kind)], n.fence, static_cast<unsigned long long>(n.value), static_cast<unsigned long long>(n.done), n.thread);
        }
        lines.emplace_back(s);
        i = end;
    }
    if (lines.size() > most) {   // the beginning and the end say most
        const size_t cut = lines.size() - most;
        lines.erase(lines.begin() + ptrdiff_t(most / 2), lines.begin() + ptrdiff_t(most / 2 + cut));
        lines.insert(lines.begin() + ptrdiff_t(most / 2), "          ... " + std::to_string(cut) + " lines left out");
    }
    return lines;
}

// Waits that were not over when they were asked for, until they are: a thread looks every two milliseconds.
struct Open { Microsoft::WRL::ComPtr<ID3D12Fence> fence; uint64_t value{}; long long asked{}; bool main{}, cpu{}; };

class Recorder {
    static constexpr size_t size = 8192;   // a power of two
    std::array<Note, size> ring{};
    std::atomic<uint32_t> next{};
    std::mutex openLock;
    std::vector<Open> open;
    std::vector<std::string> over;
    long long lastPresent{};
    unsigned told{}, frames{};
    std::atomic<bool> watching{};

    void watch() {
        for (;;) {
            Sleep(2);
            std::lock_guard<std::mutex> g(openLock);
            std::erase_if(open, [&](const Open& o) {
                const long long t = now();
                const auto reached = o.fence->GetCompletedValue();
                if (reached < o.value && ms(t - o.asked) < 5000) return false;
                const double took = ms(t - o.asked);
                if (took > 25 && over.size() < 64) {
                    char s[200];
                    snprintf(s, sizeof(s), "the %s for %p = %llu, asked %.1f ms ago, %s", o.cpu ? "thread's wait" : o.main ? "main queue's wait" : "other queue's wait",
                             static_cast<void*>(o.fence.Get()), static_cast<unsigned long long>(o.value), took, reached < o.value ? "is still open" : "is over now");
                    over.emplace_back(s);
                }
                return true;
            });
        }
    }
public:
    void note(Kind kind, const void* queue, bool main, ID3D12Fence* fence, uint64_t value, bool ours) {
        Note n{now(), queue, fence, value, fence ? fence->GetCompletedValue() : 0, GetCurrentThreadId(), kind, ours, main};
        ring[next.fetch_add(1, std::memory_order_relaxed) % size] = n;
        if ((kind != Kind::wait && kind != Kind::cpuWait) || !fence || n.done >= value) return;
        if (!watching.exchange(true)) std::thread([this] { watch(); }).detach();
        std::lock_guard<std::mutex> g(openLock);
        if (open.size() < 64) open.push_back({fence, value, n.at, main, kind == Kind::cpuWait});
    }
    // Once a present, on the presenting thread, at its beginning.
    template <class Say> void present(Say&& say) {
        const long long t = now(), from = lastPresent;
        lastPresent = t;
        std::vector<std::string> waits;
        { std::lock_guard<std::mutex> g(openLock); waits.swap(over); }
        // Two usual frames, too, to compare with.
        const bool usual = ++frames == 1500 || frames == 6000;
        if (!from || (ms(t - from) < 60 && !usual) || told >= 60) return;
        ++told;
        const uint32_t end = next.load(std::memory_order_relaxed), count = std::min(end, uint32_t(size - 64));
        std::vector<Note> notes;
        for (uint32_t i = end - count; i != end; ++i) {
            const Note n = ring[i % size];
            if (n.at >= from - (t - from) / 4 && n.at <= t) notes.push_back(n);   // and a little of the frame before
        }
        std::stable_sort(notes.begin(), notes.end(), [](const Note& a, const Note& b) { return a.at < b.at; });
        char s[160];
        snprintf(s, sizeof(s), "a frame of %.1f ms, tick %llu, %zu notes", ms(t - from), static_cast<unsigned long long>(GetTickCount64()), notes.size());
        say(s);
        for (const auto& w : waits) say(w.c_str());
        for (const auto& l : tell(notes, from, ms(1))) say(l.c_str());
    }
};
inline Recorder& recorder() { static auto& r = *new Recorder; return r; }
inline void note(Kind kind, const void* queue, bool main, ID3D12Fence* fence, uint64_t value, bool ours) {
    if (on()) recorder().note(kind, queue, main, fence, value, ours);
}
} // namespace ac6::stall
