#pragma once
// The constant-buffer views the game makes in a frame, taken down without the recording threads getting in each other's way.
//
// replay_stereo.cpp (HkCreateCbv, NoteCopySource) puts each view of a frame, fifteen thousand in a fight, at the next
// place of one shared array: a count for the log and one of places, both added to by every thread. On 12-23 the eleven
// recording threads spent 6 to 7 % of their time on these two additions alone, a thousand cycles for each view, because
// the cache lines were always at another core. Here every thread writes to a list of its own, and the presenting
// thread empties them all.
//
// Which frame a view belongs to: the engine writes the next frame's first blocks before this frame's present, so views
// made after the frame's last submission wait for the next take. The shared array told them apart by place (the count at
// the last submission); here each view carries the number of submissions so far.
//
// AC6VR_VIEW_LISTS=0 the shared array, 1 these lists (default), 1a the two in turns of three seconds.
// The census of the replay always reads the shared array.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <new>
#include <utility>
#include <vector>
#include <windows.h>
#include <intrin.h>
#include "light_level.hpp"

#pragma warning(push)
#pragma warning(disable : 4324)   // padded because of alignas: that is what it is for
namespace ac6::views {

class Lists {
public:
    using View = std::pair<uint64_t, uint32_t>;   // address, bytes
    static constexpr uint32_t room = 1u << 13;    // of one thread between two takes: 192 KB, five times what a fight needs
    static constexpr size_t restRoom = 1u << 16;  // for what does not fit there; as much as the shared array had
private:
    struct Entry { uint64_t at, time; uint32_t bytes, after; };   // after: submissions before it
    // One thread writes, one empties. Each count on a line of its own.
    struct alignas(64) List {
        alignas(64) std::atomic<uint32_t> written{};
        uint32_t seenRead{};                      // the writer's last look at `read`
        alignas(64) std::atomic<uint32_t> read{};
        std::array<Entry, room> entries;
        HANDLE writer{};                          // the thread it belongs to; under restLock
    };
    static constexpr int most = 64;               // threads; the ones after that share `rest`
    std::array<std::atomic<List*>, most> lists{};
    alignas(64) std::atomic<int> used{};
    alignas(64) std::atomic<uint32_t> submissions{};
    std::mutex restLock;
    std::vector<Entry> rest;
    std::atomic<bool> full{};                     // of `rest`: nobody empties the lists, so nobody waits for the lock either
    std::atomic<uint64_t> squeezed{};             // views that went the slow way, for the log
    std::vector<View> gone;
    std::atomic<int> written{};                   // threads since the start
    static inline std::atomic<uint64_t> serial{};
    const uint64_t me = serial.fetch_add(1) + 1;  // not the address: the next one may lie at the same place

    List* mine() {
        static thread_local List* own = nullptr;
        static thread_local uint64_t of = 0;
        if (of == me) return own;
        of = me;
        own = nullptr;
        HANDLE thread{};
        DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &thread, SYNCHRONIZE, FALSE, 0);
        std::lock_guard hold(restLock);
        written.fetch_add(1, std::memory_order_relaxed);
        const int k = used.load(std::memory_order_relaxed);
        if (k < most) {
            own = new (std::nothrow) List;
            if (own) own->writer = thread;
            lists[size_t(k)].store(own, std::memory_order_release);
            used.store(k + 1, std::memory_order_release);
            if (own) return own;
        } else if (thread) {   // the game may start new threads for each sortie: one that has ended needs its list no more
            uint32_t least = room;             // the emptiest: several may end and begin between two takes
            for (auto& l : lists) {
                List* old = l.load(std::memory_order_relaxed);
                if (!old || !old->writer || WaitForSingleObject(old->writer, 0) != WAIT_OBJECT_0) continue;
                const uint32_t held = old->written.load(std::memory_order_acquire) - old->read.load(std::memory_order_acquire);
                if (held < least) { least = held; own = old; }
            }
            if (own) {
                CloseHandle(own->writer);
                own->writer = thread;   // what it holds is emptied as before; the counts go on
                return own;
            }
        }
        if (thread) CloseHandle(thread);
        return nullptr;
    }
    static bool before(const Entry& e, uint32_t now) { return int32_t(now - e.after) > 0; }
public:
    Lists() = default;
    Lists(const Lists&) = delete;
    Lists& operator=(const Lists&) = delete;
    ~Lists() { for (auto& l : lists) if (List* x = l.load()) { if (x->writer) CloseHandle(x->writer); delete x; } }   // no thread adds any more

    // Any thread.
    void add(uint64_t at, uint32_t bytes) {
        const Entry e{at, __rdtsc(), bytes, submissions.load(std::memory_order_acquire)};
        if (List* l = mine()) {
            const uint32_t w = l->written.load(std::memory_order_relaxed);
            if (w - l->seenRead >= room) l->seenRead = l->read.load(std::memory_order_acquire);
            if (w - l->seenRead < room) {
                l->entries[w % room] = e;
                l->written.store(w + 1, std::memory_order_release);
                return;
            }
        }
        if (full.load(std::memory_order_relaxed)) return;
        std::lock_guard hold(restLock);
        if (rest.size() < restRoom) rest.push_back(e); else full.store(true, std::memory_order_relaxed);
        squeezed.fetch_add(1, std::memory_order_relaxed);
    }
    // The game submits lists to the queue it presents on, not inside the present.
    void submitted() { submissions.fetch_add(1, std::memory_order_acq_rel); }
    // The presenting thread, once a frame: what was made before the last submission, in no order. The rest stays for the
    // next take. Gives how many stay.
    size_t take(std::vector<View>& out) {
        const uint32_t now = submissions.load(std::memory_order_acquire);
        const int n = std::min(used.load(std::memory_order_relaxed), most);
        size_t stay = 0, due = 0;
        std::array<uint32_t, most> end{};
        for (int k = 0; k < n; ++k)
            if (List* l = lists[size_t(k)].load(std::memory_order_acquire)) {
                end[size_t(k)] = l->written.load(std::memory_order_acquire);
                due += end[size_t(k)] - l->read.load(std::memory_order_relaxed);
            }
        out.reserve(out.size() + due);
        for (int k = 0; k < n; ++k) {
            List* l = lists[size_t(k)].load(std::memory_order_relaxed);
            if (!l) continue;
            const uint32_t w = end[size_t(k)];
            uint32_t r = l->read.load(std::memory_order_relaxed);
            for (; r != w; ++r) {   // a thread's own views are in order
                const Entry& e = l->entries[r % room];
                if (!before(e, now)) break;
                out.push_back({e.at, e.bytes});
            }
            l->read.store(r, std::memory_order_release);
            stay += w - r;
        }
        std::lock_guard hold(restLock);
        size_t keep = 0;
        for (const Entry& e : rest) { if (before(e, now)) out.push_back({e.at, e.bytes}); else rest[keep++] = e; }
        rest.resize(keep);
        full.store(false, std::memory_order_relaxed);
        return stay + keep;
    }
    // The presenting thread: the same views in the order in which they were made, and they stay. Until `look` says false.
    template <class F> void peek(F&& look) {
        const uint32_t now = submissions.load(std::memory_order_acquire);
        struct Head { const Entry* next; const List* list; uint32_t read, written; };
        std::array<Head, most + 1> heads;
        size_t n = 0;
        const auto show = [&](Head& h) {   // the next one of this list, or none
            h.next = h.read != h.written ? (h.list ? &h.list->entries[h.read % room] : &rest[h.read]) : nullptr;
            if (h.next && !before(*h.next, now)) h.next = nullptr;
            ++h.read;
            return h.next != nullptr;
        };
        for (int k = 0; k < std::min(used.load(std::memory_order_relaxed), most); ++k)
            if (const List* l = lists[size_t(k)].load(std::memory_order_acquire)) {
                heads[n] = {nullptr, l, l->read.load(std::memory_order_relaxed), l->written.load(std::memory_order_acquire)};
                if (show(heads[n])) ++n;
            }
        std::lock_guard hold(restLock);
        heads[n] = {nullptr, nullptr, 0, uint32_t(rest.size())};
        if (show(heads[n])) ++n;
        while (n) {
            size_t first = 0;
            for (size_t i = 1; i < n; ++i) if (heads[i].next->time < heads[first].next->time) first = i;
            if (!look(heads[first].next->at, heads[first].next->bytes)) return;
            if (!show(heads[first])) heads[first] = heads[--n];
        }
    }
    // The presenting thread, while no second eye is drawn: nobody wants them.
    void drop() { gone.clear(); take(gone); }
    [[nodiscard]] int threads() const { return written.load(std::memory_order_relaxed); }   // how many have written since the start
    [[nodiscard]] uint64_t slow() { return squeezed.exchange(0, std::memory_order_relaxed); }
};

inline constexpr int kFirst = 1;   // the same views reach the patch
[[nodiscard]] inline const light::Own& own() {
    static const light::Own v = light::own(L"AC6VR_VIEW_LISTS", 1);
    return v;
}
[[nodiscard]] inline bool requested() { return (own().value >= 0 ? own().value : kFirst) > 0; }
// Which of the two the game's threads write to. On a line of its own: every view reads it. The lists stay when the add-on
// goes: the game's threads may end later.
struct alignas(64) Way { std::atomic<bool> apart{}; Lists* const lists{new Lists}; };
inline Way way;
[[nodiscard]] inline bool apart() { return way.apart.load(std::memory_order_relaxed); }
// Once a present, on the presenting thread; both are emptied in every frame, so no view is lost at a change.
// may: the views are wanted, the replay patches from the lists, and no census wants the shared array.
inline bool step(uint64_t milliseconds, bool may) {
    const bool now = may && requested() && !(own().turns && milliseconds / 3000 % 2);
    way.apart.store(now, std::memory_order_relaxed);
    return now;
}

} // namespace ac6::views
#pragma warning(pop)
