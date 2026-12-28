#pragma once
// The camera patch of the second eye reads the frame's constants from a copy in the graphics card's own memory.
//
// Between the two eyes a compute pass looks through every constant view of the frame (about 8000) for the camera, several times over, and
// moves what it finds to the second eye (kPatchHLSL in replay_stereo.cpp). The game keeps those constants in system memory, so each look
// went over the bus: 0.5 to 0.7 ms a frame in a mission, measured 2026-12-23. Here the parts of that memory the views cover are copied
// once, on a copy queue of its own while the left eye is still drawn, and the pass looks at the copy. What it changes goes into both: the
// game's memory, for the right eye, and the copy, so that the later looks see what the earlier ones did, as before.
//
// The copy waits until the frame before has put its own changes back, and the pass waits for the copy. A frame that needs more room than
// there is reads the game's memory as before, and there is room from the next one on.
//
// AC6VR_PATCH_COPY=0 no copy, 1 the copy on its own queue, 2 the copy right before the pass, on the game's queue. With "a" behind it the
// copy is used in turns of three seconds with the game's memory, to compare the times in one run.
#include <windows.h>
#include <d3d12.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <utility>
#include <vector>
#include "light_level.hpp"

namespace ac6::patchcopy {

inline constexpr int kFirst = 1;   // the same values are written: nothing to see (tests/patch_copy.cpp)
inline const light::Own& own() {
    static const light::Own v = light::own(L"AC6VR_PATCH_COPY", 2);
    return v;
}
[[nodiscard]] inline int requested() { return own().value >= 0 ? own().value : kFirst; }
[[nodiscard]] inline bool resting(uint64_t milliseconds) { return own().turns && milliseconds / 3000 % 2; }

struct Piece { uint32_t from, to, bytes; };   // where in the game's memory, where in the copy

// The ranges to copy: views in ascending order, joined where they overlap or nearly touch.
class Pieces {
    std::vector<Piece> all;
    uint32_t used{};
public:
    static constexpr uint32_t gap = 4096, align = 256;
    void clear() { all.clear(); used = 0; }
    // What to add to an offset in the game's memory to find it in the copy (it may wrap around).
    uint32_t add(uint32_t from, uint32_t bytes) {
        const uint32_t end = (from + bytes + 15) & ~15u;
        if (all.empty() || from > all.back().from + all.back().bytes + gap) all.push_back({from & ~(align - 1), used, 0});
        Piece& p = all.back();
        p.bytes = std::max(p.bytes, end - p.from);
        used = (p.to + p.bytes + align - 1) & ~(align - 1);
        return p.to - p.from;
    }
    [[nodiscard]] uint32_t bytes() const { return used; }
    [[nodiscard]] const std::vector<Piece>& list() const { return all; }
};

// All of it on the thread that presents.
class Copy {
public:
    static constexpr int slots = 4;                      // GpuPatcher::kSlots
    static constexpr uint64_t least = 16ull << 20, most = 256ull << 20;
    Pieces pieces;

    [[nodiscard]] ID3D12Resource* memory() const { return room; }
    [[nodiscard]] bool failed() const { return broken; }
    // After the pieces are known: is there room for them? If not, there will be for the next frame. `free` is the value the replay's fence
    // reaches when nothing on its way uses the old room any more.
    bool fits(ID3D12Device* dev, ID3D12Fence* replay, uint64_t free) {
        if (old && replay->GetCompletedValue() >= oldFree) { old->Release(); old = nullptr; }
        const uint64_t want = pieces.bytes();
        if (broken || !want) return false;
        if (want <= size) return true;
        if (old || want > most) return false;
        uint64_t bytes = least;
        while (bytes < 2 * want && bytes < most) bytes *= 2;
        const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT, D3D12_CPU_PAGE_PROPERTY_UNKNOWN, D3D12_MEMORY_POOL_UNKNOWN, 0, 0};
        const D3D12_RESOURCE_DESC d{D3D12_RESOURCE_DIMENSION_BUFFER, 0, bytes, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0},
                                    D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
        ID3D12Resource* made = nullptr;
        if (FAILED(dev->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&made)))) {
            broken = true;
            return false;
        }
        old = room; oldFree = free;
        room = made; size = bytes;
        return false;
    }
    // Into a list of the game's queue, while `ring` can be read. Leaves the copy ready to be read and written by a compute pass.
    void into(ID3D12GraphicsCommandList* game, ID3D12Resource* ring) const {
        for (const Piece& p : pieces.list()) game->CopyBufferRegion(room, p.to, ring, p.from, p.bytes);
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {room, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS};
        game->ResourceBarrier(1, &b);
    }
    // On the queue of its own, once `replay` has reached `after`. The slot's previous use is over. Then before() has to be called.
    bool submit(ID3D12Device* dev, ID3D12Resource* ring, ID3D12Fence* replay, uint64_t after, int slot) {
        if (!start(dev)) return false;
        if (FAILED(alloc[slot]->Reset()) || FAILED(list->Reset(alloc[slot], nullptr))) { broken = true; return false; }
        for (const Piece& p : pieces.list()) list->CopyBufferRegion(room, p.to, ring, p.from, p.bytes);
        if (FAILED(list->Close())) { broken = true; return false; }
        ID3D12CommandList* one = list;
        if (FAILED(queue->Wait(replay, after))) { broken = true; return false; }
        queue->ExecuteCommandLists(1, &one);
        if (FAILED(queue->Signal(done, ++value))) { broken = true; return false; }
        waiting = true;
        return true;
    }
    // The game's queue waits here for the copy of this frame, if one was submitted.
    template <class Wait> void before(ID3D12CommandQueue* q, Wait&& wait) {
        if (std::exchange(waiting, false)) wait(q, done, value);
    }

private:
    bool start(ID3D12Device* dev) {
        if (tried) return list != nullptr;
        tried = true;
        const D3D12_COMMAND_QUEUE_DESC q{D3D12_COMMAND_LIST_TYPE_COPY, D3D12_COMMAND_QUEUE_PRIORITY_NORMAL, D3D12_COMMAND_QUEUE_FLAG_NONE, 0};
        bool ok = SUCCEEDED(dev->CreateCommandQueue(&q, IID_PPV_ARGS(&queue))) && SUCCEEDED(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&done)));
        for (auto*& a : alloc) ok = ok && SUCCEEDED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_COPY, IID_PPV_ARGS(&a)));
        ok = ok && SUCCEEDED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_COPY, alloc[0], nullptr, IID_PPV_ARGS(&list)));
        if (ok) { queue->SetName(L"AC6VR constants"); list->Close(); }
        else { broken = true; list = nullptr; }
        return ok;
    }
    ID3D12CommandQueue* queue{};
    ID3D12Fence* done{};
    uint64_t value{};
    ID3D12CommandAllocator* alloc[slots]{};
    ID3D12GraphicsCommandList* list{};
    ID3D12Resource *room{}, *old{};
    uint64_t size{}, oldFree{};
    bool tried{}, broken{}, waiting{};
};
inline Copy copy;

} // namespace ac6::patchcopy
