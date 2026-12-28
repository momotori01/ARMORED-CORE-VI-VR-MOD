// patch_copy_test [--time] [the generated ac6_replay.cpp]
// The camera patch of the replay (kPatchHLSL in the generated ac6_replay.cpp) from a copy of the frame's constants (src/patch_copy.hpp):
// the same bytes have to come out as when it reads the game's memory itself. On the software device; made-up frames that hold every kind
// of value the patch moves; where the shader has CSFindScene, also frames without the block that CSFind knows, so that the camera has to
// come from a scene block. With --time on the first graphics card: what each way costs there. And blocks with something that is no number for a place: no cameras.
#include "patch_copy.hpp"
#include <dxgi1_6.h>
#include <d3dcompiler.h>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <random>
#include <string>
#include <string_view>
#ifndef AC6_REPLAY_SOURCE
#define AC6_REPLAY_SOURCE "ac6_replay.cpp"
#endif
using namespace ac6;
static int bad;
static void check(bool ok, const char* what) { if (!ok) { ++bad; printf("FAIL %s\n", what); } }

static std::string shader(const char* path) {
    std::ifstream f(path, std::ios::binary);
    std::string s((std::istreambuf_iterator<char>(f)), {}), out;
    size_t at = s.find("const char kPatchHLSL[] = R\"(");
    if (at == s.npos) return out;
    at = s.find("R\"(", at);
    while (at != s.npos) {   // neighbouring raw strings: one text
        const size_t end = s.find(")\"", at);
        if (end == s.npos) return {};
        out.append(s, at + 3, end - at - 3);
        const size_t next = s.find_first_not_of(" \t\r\n", end + 2);
        if (next == s.npos || s.compare(next, 3, "R\"(")) break;
        at = next;
    }
    return out;
}

struct View { uint32_t at, size; bool operator==(const View&) const = default; auto operator<=>(const View&) const = default; };
struct Frame { std::vector<float> ring; std::vector<View> views; std::array<float, 24> k{}; };
using V3 = std::array<float, 3>;
static float dot(V3 a, V3 b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// A frame's constants: blocks one after the other, now and then a hole, each seen through several views.
// known: with blocks as CSFind wants them. Without: the camera stands in the scene blocks only (CSFindScene).
static Frame make(uint32_t ringBytes, uint32_t blocks, unsigned seed, bool known = true) {
    std::mt19937 r(seed);
    const auto real = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(r); };
    const auto pick = [&](uint32_t n) { return std::uniform_int_distribution<uint32_t>(0, n - 1)(r); };
    Frame f;
    f.ring.resize(ringBytes / 4);
    for (float& x : f.ring) x = real(-5, 5);
    const float a = real(-3, 3), b = real(-.6f, .6f);
    const V3 R{cosf(a), 0, -sinf(a)}, F{sinf(a) * cosf(b), sinf(b), cosf(a) * cosf(b)};
    const V3 U{F[1] * R[2] - F[2] * R[1], F[2] * R[0] - F[0] * R[2], F[0] * R[1] - F[1] * R[0]};
    const V3 P{real(-900, 900), real(20, 300), real(-900, 900)}, D{.032f * R[0], .032f * R[1], .032f * R[2]};
    const V3 axes[3]{R, U, F};
    const float px = .9f, py = 1.2f, nearest = .1f;
    const auto put = [&](uint32_t at, float x, float y, float z, float w) { const float v[4]{x, y, z, w}; memcpy(&f.ring[at / 4], v, 16); };
    const auto row = [&](uint32_t at, V3 v, float w) { put(at, v[0], v[1], v[2], w); };
    const V3 sun{.48f, -.6f, .64f}, side{.8f, .6f, 0}, up{-.384f, .512f, .768f};
    const V3 light[3]{side, up, sun};
    const auto inView = [&](V3 v) { return V3{dot(v, R), dot(v, U), dot(v, F)}; };
    static constexpr uint32_t sizes[]{256, 256, 256, 256, 512, 512, 768, 1024, 1280, 2048, 2048, 4352, 6144, 13312};
    uint32_t at = 256 * (1 + pick(64));
    for (uint32_t i = 0; i < blocks; ++i) {
        const uint32_t size = i == 7 ? 65536 : sizes[pick(uint32_t(std::size(sizes)))];
        if (!pick(40)) at += 256 * pick(200);
        if (at + size > ringBytes) break;
        for (uint32_t n = 0; n < size / 256; ++n) {   // something for the patch in most of the quarters of a kilobyte
            const uint32_t o = at + n * 256 + 16 * pick(4);
            const uint32_t kind = pick(9);
            if (kind == 0) { for (int j = 0; j < 3; ++j) row(o + 16 * j, axes[j], -dot(axes[j], P)); put(o + 48, 0, 0, 0, 1); }
            if (kind == 1) for (int j = 0; j < 3; ++j) put(o + 16 * j, R[j], U[j], F[j], P[j]);
            if (kind == 2) { row(o + 4 * pick(4) , P, 1); }
            if (kind == 3) put(o, -dot(R, P), -dot(U, P), -dot(F, P), 1);
            if (kind == 4) { for (int j = 0; j < 3; ++j) put(o + 16 * j, R[j] / px, U[j] / py, P[j] / nearest, F[j]); put(o + 48, 0, 0, 1 / nearest, 0); }
            if (kind == 5) { put(o, 3.4e38f, -3.4e38f, 3.4e38f, 1); put(o + 16, NAN, INFINITY, 0, 1); put(o + 32, 0, 0, 0, 1); }
            if (kind == 6) { put(o, 1, 0, 0, 0); put(o + 16, 0, 1, 0, 0); put(o + 32, 0, 0, 1, 0); put(o + 48, 0, 0, 0, 1); }
        }
        if (size >= 512 && pick(3)) {   // a light's matrix in the world, and the same from view space
            const float scale = real(.01f, .1f);
            for (int j = 0; j < 3; ++j) {
                const V3 w{light[j][0] * scale, light[j][1] * scale, light[j][2] * scale}, m = inView(w);
                const float t = real(-3, 3);
                row(at + 64 + 16 * j, w, t);
                row(at + 176 + 16 * j, m, dot(w, P) + t);
            }
            put(at + 112, 0, 0, 0, 1); put(at + 224, 0, 0, 0, 1);
        } else if (size >= 1024) {     // others of the same light, without the one in the world
            for (int c = 0; c < 3; ++c) {
                const float scale = real(.001f, .2f);
                for (int j = 0; j < 3; ++j) { const V3 m = inView(light[j]); put(at + 512 + 64 * c + 16 * j, m[0] * scale, m[1] * scale, m[2] * scale, real(-40, 40)); }
                put(at + 512 + 64 * c + 48, 0, 0, 0, 1);
            }
        }
        if (known && size >= 256 && i % 5 == 0) {   // a scene block as CSFind wants it
            for (int j = 0; j < 3; ++j) row(at + 16 * j, axes[j], -dot(axes[j], P));
            put(at + 48, 0, 0, 0, 1);
            put(at + 64, px, 0, 0, 0); put(at + 80, 0, py, 0, 0); put(at + 96, 0, 0, 0, nearest); put(at + 112, 0, 0, 1, 0);
            row(at + 240, P, 1);
        } else if (size == 2048) {         // ... and as AC6 has it
            row(at + 48, P, 1);
            row(at + 448, {P[0] + .2f, P[1], P[2] - .1f}, 1);
            if (!known) {   // whole: the view and the projection too
                for (int j = 0; j < 3; ++j) row(at + 80 + 16 * j, axes[j], -dot(axes[j], P));
                put(at + 256, px, 0, 0, 0); put(at + 272, 0, py, 0, 0); put(at + 288, 0, 0, 0, nearest); put(at + 304, 0, 0, 1, 0);
            }
        }
        f.views.push_back({at, size});
        for (uint32_t n = pick(5); n; --n) {
            const uint32_t from = 256 * pick(size / 256), rest = size - from;
            f.views.push_back({at + from, std::min(rest, sizes[pick(uint32_t(std::size(sizes)))])});
        }
        if (!pick(6)) f.views.push_back({at + 16, std::min(size - 16, 16 * (4 + pick(24)))});   // a copy's source
        at += size;
    }
    std::sort(f.views.begin(), f.views.end());
    f.views.erase(std::unique(f.views.begin(), f.views.end()), f.views.end());
    const float k[24]{R[0], R[1], R[2], 0, U[0], U[1], U[2], 0, F[0], F[1], F[2], 0, P[0], P[1], P[2], 0, D[0], D[1], D[2], 1};
    memcpy(f.k.data(), k, sizeof k);
    const uint32_t count = uint32_t(f.views.size());
    memcpy(&f.k[20], &count, 4);
    return f;
}

enum Way { Direct, Itself, Before, Beside };   // the game's memory; the same through the new shader; a copy right before; on its own queue
struct Out { std::vector<float> patched, after; std::array<uint32_t, 64> said{}; double ms{}; };
template <class T> static void drop(T*& p) { if (p) { p->Release(); p = nullptr; } }

struct Gpu {
    ID3D12Device* dev{};
    ID3D12CommandQueue* queue{};
    ID3D12CommandAllocator* alloc{};
    ID3D12GraphicsCommandList* list{};
    ID3D12Fence* fence{};
    uint64_t value{};
    ID3D12RootSignature* root{};
    struct Step { const char* name; uint32_t views; };   // views in one group; 0: one group for all
    std::vector<Step> steps;                             // in the order of GpuPatchList; the last one puts back
    bool scene{};                                        // the shader has CSFindScene
    ID3D12PipelineState* pso[2][8]{};
    ID3D12Resource *ring{}, *views{}, *stat{}, *undo{}, *mark{}, *back{};
    float* ringCpu{};
    uint32_t* viewsCpu{};
    ID3D12QueryHeap* times{};
    double tick{};
    uint32_t ringBytes{};
    patchcopy::Copy copy;
    static constexpr uint32_t most = 32768;

    ID3D12Resource* buffer(D3D12_HEAP_PROPERTIES heap, uint64_t bytes, bool write, D3D12_RESOURCE_STATES state) {
        const D3D12_RESOURCE_DESC d{D3D12_RESOURCE_DIMENSION_BUFFER, 0, bytes, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
                                    write ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE};
        ID3D12Resource* r = nullptr;
        dev->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, state, nullptr, IID_PPV_ARGS(&r));
        return r;
    }
    bool start(const std::string& text, uint32_t bytes, bool real) {
        IDXGIFactory4* factory = nullptr;
        IDXGIAdapter1* adapter = nullptr;
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return false;
        if (FAILED(real ? factory->EnumAdapters1(0, &adapter) : factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)))) return false;
        if (FAILED(D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev)))) return false;
        ringBytes = bytes;
        const D3D12_COMMAND_QUEUE_DESC q{D3D12_COMMAND_LIST_TYPE_DIRECT, 0, D3D12_COMMAND_QUEUE_FLAG_NONE, 0};
        dev->CreateCommandQueue(&q, IID_PPV_ARGS(&queue));
        dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc));
        dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc, nullptr, IID_PPV_ARGS(&list));
        dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence));
        if (!queue || !list || !fence) return false;
        list->Close();
        D3D12_ROOT_PARAMETER p[7]{};
        p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; p[0].Constants = {0, 0, 24};
        p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        for (UINT i = 2; i < 7; ++i) { p[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV; p[i].Descriptor = {i - 2, 0}; }
        const D3D12_ROOT_SIGNATURE_DESC rs{7, p, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ID3DBlob *blob = nullptr, *err = nullptr;
        if (FAILED(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err)) ||
            FAILED(dev->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root)))) return false;
        drop(blob);
        const D3D_SHADER_MACRO copied[]{{"SEEN_COPY", "1"}, {nullptr, nullptr}};
        scene = text.find("void CSFindScene(") != text.npos;
        steps = {{"CSClear", 0}, {"CSFind", 64}};
        if (scene) steps.push_back({"CSFindScene", 64});
        for (const Step& x : {Step{"CSCount", 64}, Step{"CSFold", 1}, Step{"CSFoldAll", 1}, Step{"CSPatch", 1}, Step{"CSRestore", 0}}) steps.push_back(x);
        for (int kind = 0; kind < 2; ++kind)
            for (size_t i = 0; i < steps.size(); ++i) {
                if (FAILED(D3DCompile(text.data(), text.size(), "patch", kind ? copied : nullptr, nullptr, steps[i].name, "cs_5_0", 0, 0, &blob, &err))) {
                    printf("%s: %s\n", steps[i].name, err ? static_cast<const char*>(err->GetBufferPointer()) : "not compiled");
                    return false;
                }
                D3D12_COMPUTE_PIPELINE_STATE_DESC d{};
                d.pRootSignature = root; d.CS = {blob->GetBufferPointer(), blob->GetBufferSize()};
                if (FAILED(dev->CreateComputePipelineState(&d, IID_PPV_ARGS(&pso[kind][i])))) return false;
                drop(blob); drop(err);
            }
        // The ring as the replay makes it: write-combined system memory that the graphics card may write.
        const D3D12_HEAP_PROPERTIES shared{D3D12_HEAP_TYPE_CUSTOM, D3D12_CPU_PAGE_PROPERTY_WRITE_COMBINE, D3D12_MEMORY_POOL_L0, 0, 0};
        const D3D12_HEAP_PROPERTIES up{D3D12_HEAP_TYPE_UPLOAD}, own{D3D12_HEAP_TYPE_DEFAULT}, down{D3D12_HEAP_TYPE_READBACK};
        ring = buffer(shared, ringBytes, true, D3D12_RESOURCE_STATE_GENERIC_READ);
        views = buffer(up, most * 12, false, D3D12_RESOURCE_STATE_GENERIC_READ);
        stat = buffer(own, 4096 * 4, true, D3D12_RESOURCE_STATE_COMMON);
        undo = buffer(own, 32768 * 8, true, D3D12_RESOURCE_STATE_COMMON);
        mark = buffer(own, ringBytes / 32 + 4, true, D3D12_RESOURCE_STATE_COMMON);
        back = buffer(down, uint64_t(ringBytes) * 2 + 4096, false, D3D12_RESOURCE_STATE_COPY_DEST);
        const D3D12_QUERY_HEAP_DESC h{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 2, 0};
        dev->CreateQueryHeap(&h, IID_PPV_ARGS(&times));
        UINT64 rate = 0;
        queue->GetTimestampFrequency(&rate);
        tick = rate ? 1000. / double(rate) : 0;
        return ring && views && stat && undo && mark && back && times && SUCCEEDED(ring->Map(0, nullptr, reinterpret_cast<void**>(&ringCpu))) &&
               SUCCEEDED(views->Map(0, nullptr, reinterpret_cast<void**>(&viewsCpu)));
    }
    void wait() {
        if (fence->GetCompletedValue() < value) {
            const HANDLE e = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            fence->SetEventOnCompletion(value, e);
            WaitForSingleObject(e, 60000);
            CloseHandle(e);
        }
    }
    void moved(ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
        list->ResourceBarrier(1, &b);
    }
    void settle() {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        list->ResourceBarrier(1, &b);
    }
    // What GpuPatchList and GpuRestoreList do. `keep`: read the ring back before and after the restore.
    Out run(const Frame& f, Way way, int slot, bool keep) {
        Out out;
        wait();
        if (keep) memcpy(ringCpu, f.ring.data(), ringBytes);
        const uint32_t n = uint32_t(f.views.size());
        copy.pieces.clear();
        for (uint32_t i = 0; i < n; ++i) {
            const auto v = f.views[i];
            const uint32_t stride = way == Direct ? 2 : 3;
            viewsCpu[i * stride] = v.at;
            viewsCpu[i * stride + 1] = v.size;
            if (way != Direct) viewsCpu[i * 3 + 2] = way == Itself ? 0 : copy.pieces.add(v.at, v.size);
        }
        if (way >= Before && !copy.fits(dev, fence, value + 1) && !copy.fits(dev, fence, value + 1)) { check(false, "room for the copy"); return out; }
        if (way == Beside) {
            check(copy.submit(dev, ring, fence, value, slot), "the copy's own queue");
            copy.before(queue, [](ID3D12CommandQueue* q, ID3D12Fence* on, uint64_t v) { q->Wait(on, v); });
        }
        alloc->Reset();
        list->Reset(alloc, nullptr);
        const int kind = way != Direct;
        list->EndQuery(times, D3D12_QUERY_TYPE_TIMESTAMP, 0);
        if (way == Before) copy.into(list, ring);
        moved(ring, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        list->SetComputeRootSignature(root);
        list->SetComputeRoot32BitConstants(0, 24, f.k.data(), 0);
        list->SetComputeRootShaderResourceView(1, views->GetGPUVirtualAddress());
        ID3D12Resource* const at[]{ring, stat, undo, mark, way >= Before ? copy.memory() : ring};
        for (UINT i = 0; i < 5; ++i) list->SetComputeRootUnorderedAccessView(2 + i, at[i]->GetGPUVirtualAddress());
        for (size_t i = 0; i + 1 < steps.size(); ++i) {
            const uint32_t each = steps[i].views;
            list->SetPipelineState(pso[kind][i]);
            list->Dispatch(each ? (n + each - 1) / each : 1, 1, 1);
            settle();
        }
        moved(ring, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_GENERIC_READ);
        list->EndQuery(times, D3D12_QUERY_TYPE_TIMESTAMP, 1);
        if (keep) list->CopyBufferRegion(back, 0, ring, 0, ringBytes);
        moved(stat, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->CopyBufferRegion(back, uint64_t(ringBytes) * 2, stat, 0, 256);
        moved(stat, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        moved(ring, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        list->SetPipelineState(pso[kind][steps.size() - 1]);
        list->Dispatch(512, 1, 1);
        settle();
        moved(ring, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_GENERIC_READ);
        if (keep) list->CopyBufferRegion(back, ringBytes, ring, 0, ringBytes);
        list->ResolveQueryData(times, D3D12_QUERY_TYPE_TIMESTAMP, 0, 2, back, uint64_t(ringBytes) * 2 + 1024);
        list->Close();
        ID3D12CommandList* one = list;
        queue->ExecuteCommandLists(1, &one);
        queue->Signal(fence, ++value);
        wait();
        const uint8_t* got = nullptr;
        if (FAILED(back->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&got))))) { check(false, "read back"); return out; }
        if (keep) {
            const float* v = reinterpret_cast<const float*>(got);
            out.patched.assign(v, v + ringBytes / 4);
            out.after.assign(v + ringBytes / 4, v + ringBytes / 2);
        }
        memcpy(out.said.data(), got + uint64_t(ringBytes) * 2, 256);
        uint64_t t[2];
        memcpy(t, got + uint64_t(ringBytes) * 2 + 1024, 16);
        out.ms = double(t[1] - t[0]) * tick;
        back->Unmap(0, nullptr);
        return out;
    }
};

static void pieces() {
    std::mt19937 r(5);
    for (int round = 0; round < 200; ++round) {
        std::vector<View> v;
        const uint32_t last = 1u << (16 + r() % 13);
        for (int i = 0; i < 300; ++i) { const uint32_t size = 16 * (4 + r() % 4000); v.push_back({r() % (last - 65536 + 1) & ~15u, std::min(size, 65536u)}); }
        std::sort(v.begin(), v.end());
        patchcopy::Pieces p;
        std::vector<uint32_t> to;
        for (const View& x : v) to.push_back(p.add(x.at, x.size));
        bool ok = true;
        uint32_t used = 0, ends = 0;
        for (const auto& x : p.list()) {   // in order, apart from each other on both sides, inside the ring
            ok = ok && x.to >= used && x.from >= ends && x.bytes && x.to % 256 == 0 && x.from % 256 == 0 && x.from + x.bytes <= last;
            used = x.to + x.bytes; ends = x.from + x.bytes;
        }
        ok = ok && used <= p.bytes();
        for (size_t i = 0; i < v.size(); ++i) {   // every view whole in one piece, where its difference says
            const auto in = std::find_if(p.list().begin(), p.list().end(), [&](const auto& x) { return v[i].at >= x.from && v[i].at + v[i].size <= x.from + x.bytes; });
            ok = ok && in != p.list().end() && uint32_t(v[i].at + to[i]) == in->to + (v[i].at - in->from);
        }
        if (!ok) { check(false, "the pieces hold the views"); return; }
        p.clear();
        check(!p.bytes() && p.list().empty(), "empty again");
    }
}

// Blocks that are no camera, before all of the frame's own: an upright matrix at the start and, where a camera has its place, something that is no number.
// The frame's camera and every value that is moved have to be those of the frame without them. scene: the same in the layout CSFindScene knows. known: the
// frame's own blocks are of the kind CSFind knows, else CSFindScene has to find them.
static void leftovers(Gpu& g) {
    const float none = std::numeric_limits<float>::quiet_NaN();
    struct Case { const char* name; unsigned seed; bool known, scene; V3 place; };
    for (const Case& x : {Case{"no number in z", 31, true, false, {0, 0, none}}, Case{"no number in x", 32, true, false, {none, 0, 0}}, Case{"none at all", 33, true, false, {none, none, -none}},
                          Case{"a frame of scene blocks", 34, false, false, {0, 0, none}}, Case{"as a scene block", 35, false, true, {0, 0, none}}}) {
        const Frame f = make(g.ringBytes, 90, x.seed, x.known);
        const uint32_t count = 96, each = x.scene ? 2048u : 256u, room = count * each;
        Frame with = f;
        uint32_t end = 0;
        for (View& v : with.views) { end = std::max(end, v.at + v.size); v.at += room; }
        if (end + room > g.ringBytes) { check(false, "room for what is left over"); return; }
        std::copy(f.ring.begin(), f.ring.begin() + end / 4, with.ring.begin() + room / 4);
        std::fill(with.ring.begin(), with.ring.begin() + room / 4, 0.f);
        const V3 R{f.k[0], f.k[1], f.k[2]}, U{f.k[4], f.k[5], f.k[6]}, F{f.k[8], f.k[9], f.k[10]};
        const float c = cosf(.7f), s = sinf(.7f);
        const V3 axes[3]{{c * R[0] - s * F[0], c * R[1] - s * F[1], c * R[2] - s * F[2]}, U, {s * R[0] + c * F[0], s * R[1] + c * F[1], s * R[2] + c * F[2]}};
        std::vector<View> views;
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t at = i * each, view = x.scene ? 80u : 0u, way = x.scene ? 256u : 64u;
            const auto put = [&](uint32_t o, float a, float b, float d, float w) { const float v[4]{a, b, d, w}; memcpy(&with.ring[(at + o) / 4], v, 16); };
            for (int j = 0; j < 3; ++j) put(view + 16 * j, axes[j][0], axes[j][1], axes[j][2], 0);
            put(view + 48, 0, 0, 0, 1);
            put(way, .9f, 0, 0, 0); put(way + 16, 0, 1.2f, 0, 0); put(way + 32, 0, 0, 0, .1f); put(way + 48, 0, 0, 1, 0);
            put(x.scene ? 48 : 240, x.place[0], x.place[1], x.place[2], 1);
            views.push_back({at, each});
        }
        views.insert(views.end(), with.views.begin(), with.views.end());
        with.views = std::move(views);
        const uint32_t n = uint32_t(with.views.size());
        memcpy(&with.k[20], &n, 4);
        const Out want = g.run(f, Direct, 0, true);
        for (const Way way : {Direct, Before}) {
            const Out got = g.run(with, way, way, true);
            if (want.patched.empty() || got.patched.empty()) { check(false, "the frame with leftovers ran"); return; }
            size_t other = 0;
            for (uint32_t i = 0; i < end / 4; ++i) other += memcmp(&want.patched[i], &got.patched[i + room / 4], 4) != 0;
            printf("leftovers, %s, way %d: the camera's kind %u and %u, view rows %u and %u, camera blocks %u and %u, %zu values not as without them\n", x.name, int(way),
                   want.said[0], got.said[0], want.said[1], got.said[1], want.said[6], got.said[6], other);
            check(got.said[0] == want.said[0] && !memcmp(&got.said[8], &want.said[8], 12) && !memcmp(&got.said[20], &want.said[20], 12), "the camera is the frame's, not a leftover");
            check(got.said[6] == want.said[6] && got.said[7] == want.said[7], "leftovers are not counted as cameras");
            check(!other, "every value moved as without the leftovers");
            check(!memcmp(got.after.data(), with.ring.data(), g.ringBytes), "put back after the leftovers");
        }
    }
}

static int timed(const std::string& text) {
    Gpu g;
    if (!g.start(text, 128u << 20, true)) { printf("FAIL the shaders or the device\n"); return 1; }
    for (const uint32_t blocks : {1500u, 3000u}) {
        const Frame f = make(g.ringBytes, blocks, 11);
        memcpy(g.ringCpu, f.ring.data(), g.ringBytes);
        double ms[4]{};
        for (int way = 0; way < 4; ++way) {
            std::vector<double> t;
            for (int i = 0; i < 60; ++i) t.push_back(g.run(f, Way(way), i % 4, false).ms);
            std::sort(t.begin(), t.end());
            ms[way] = t[t.size() / 2];
        }
        uint64_t all = 0;
        for (const View& v : f.views) all += v.size;
        printf("%zu views, %.2f MB looked at, %zu pieces of %.2f MB: the game's memory %.3f ms, through the new shader %.3f, copy right before %.3f, copy beside %.3f\n",
               f.views.size(), double(all) / 1048576, g.copy.pieces.list().size(), g.copy.pieces.bytes() / 1048576., ms[0], ms[1], ms[2], ms[3]);
    }
    return 0;
}

int main(int argc, char** argv) {
    const bool time = argc > 1 && std::string_view(argv[1]) == "--time";
    const char* const file = argc > 1 + time ? argv[1 + time] : AC6_REPLAY_SOURCE;
    const auto text = shader(file);
    if (text.empty()) { printf("FAIL no shader\n"); return 1; }
    if (time) return timed(text);
    pieces();
    Gpu g;
    if (!g.start(text, 4u << 20, false)) { printf("FAIL the shaders or the device\n"); return 1; }
    if (g.scene) leftovers(g);
    int slot = 0;
    if (!g.scene) printf("the shader has no CSFindScene: frames with a known block only\n");
    for (unsigned seed = 1; seed <= (g.scene ? 9u : 6u); ++seed) {
        const bool known = seed <= 6;
        const Frame f = make(g.ringBytes, 60 + 60 * (known ? seed : 2 * (seed - 6)), seed, known);
        const Out want = g.run(f, Direct, 0, true);
        check(!memcmp(want.after.data(), f.ring.data(), g.ringBytes), "as it is now: put back");
        size_t moved = 0;
        for (size_t i = 0; i < want.patched.size(); ++i) moved += memcmp(&want.patched[i], &f.ring[i], 4) != 0;
        // found, rows, inverse rows, positions, translations by columns, inverse view-projections, folds
        for (const int i : {0, 1, 2, 3, 4, 5, 49}) if (!want.said[i]) { printf("  frame %u: nothing of kind %d\n", seed, i); check(false, "the frame holds every kind"); }
        check(want.said[0] == (known ? 1u : 2u), known ? "the camera from the block that CSFind knows" : "the camera from a scene block");
        check(want.said[48] < 32768 && moved > 200, "values moved, and all of them kept for the way back");
        for (const Way way : {Itself, Before, Beside, Beside, Before}) {
            const Out got = g.run(f, way, slot++ % 4, true);
            static constexpr const char* names[]{"", "the ring itself through the new shader", "a copy right before", "a copy on its own queue"};
            if (got.patched.empty()) continue;
            size_t other = 0;
            for (size_t i = 0; i < got.patched.size(); ++i) other += memcmp(&want.patched[i], &got.patched[i], 4) != 0;
            if (other) printf("  frame %u, %s: %zu of %zu values differ\n", seed, names[way], other, moved);
            check(!other, names[way]);
            check(got.said[0] == want.said[0] && got.said[48] == want.said[48], "found in the same way, and as many values moved");
            check(!memcmp(got.after.data(), f.ring.data(), g.ringBytes), "put back");
        }
        printf("frame %u: %zu views, %zu values moved, %zu pieces, %u KB\n", seed, f.views.size(), moved, g.copy.pieces.list().size(), g.copy.pieces.bytes() >> 10);
    }
    printf("%d failed\n", bad);
    return bad != 0;
}
