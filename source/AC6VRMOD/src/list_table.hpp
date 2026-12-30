#pragma once
// Newer Windows ("D3D12 runtime bypass", first seen with preview build 28120 in the report of 12-29: things outside came and went) hands a command
// list another function table when it is reset: 33 of its functions, every draw among them, lead straight into the graphics driver, past the code our
// hooks sit in. The right eye then gets no draws, and the visibility queries that it does get write "nothing seen" over the game's own answers.
// A list that was only just made has the runtime's own table. Its functions stay good while a list records, so every reset puts that table back.
// A list that keeps its table is not touched. https://microsoft.github.io/DirectX-Specs/d3d/D3D12RuntimeBypass.html
#include <atomic>
namespace ac6::listtable {
struct Table {
    std::atomic<void**> own{};            // the runtime's, from a new direct list
    std::atomic<long> back{}, late{};     // resets that needed it; lists closed with another table all the same
    static void**& of(void* list) { return *static_cast<void***>(list); }
    // Close, Reset and ResourceBarrier never lead to the driver: a table with others there is not the runtime's doing.
    static bool same(void** a, void** b) { return a[9] == b[9] && a[10] == b[10] && a[26] == b[26]; }
    // The table to hook: a new list's, unless the two are no relatives.
    void** learn(void* submitted, void* fresh) {
        void** const at = of(submitted);
        void** const kept = fresh && same(of(fresh), at) ? of(fresh) : at;
        own.store(kept, std::memory_order_release);
        return kept;
    }
    bool other(void* list) const {
        void** const kept = own.load(std::memory_order_acquire);
        return kept && of(list) != kept && same(of(list), kept);
    }
    bool putBack(void* list) {            // after a reset, by the thread that records the list; true the first time
        if (!other(list)) return false;
        of(list) = own.load(std::memory_order_relaxed);
        return back.fetch_add(1, std::memory_order_relaxed) == 0;
    }
    bool closing(void* list) { return other(list) && late.fetch_add(1, std::memory_order_relaxed) == 0; }
};
inline Table table;
}
