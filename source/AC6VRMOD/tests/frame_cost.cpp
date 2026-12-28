// src/frame_cost.hpp: how the stamps become parts, and the whole meter on a software device.
#include "frame_cost.hpp"
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
using namespace ac6::framecost;
using Microsoft::WRL::ComPtr;

static int failed;
#define CHECK(x) do { if (!(x)) { std::cout << "FAIL " << __LINE__ << ": " #x "\n"; ++failed; } } while (0)
#define HR(x) do { const HRESULT hr_ = (x); if (FAILED(hr_)) { std::cout << "FAIL " << __LINE__ << ": " #x " " << std::hex << hr_ << "\n"; std::exit(1); } } while (0)

static bool same(double a, double b) { return std::abs(a - b) < 1e-6; }

static void parts() {
    // 1 tick = 1 ms. The game draws 10..20 and 25..40 (5 idle), the second run 40..52, the left eye 60..67 with two marks.
    std::vector<Stamp> frame{
        {10, {Gpu::idle}}, {20, {Gpu::game}}, {25, {Gpu::idle}}, {40, {Gpu::game}},
        {63, {Gpu::warp}}, {65, {Gpu::cabin}},               // recorded before their submission's own stamps
        {40, {Gpu::idle}}, {52, {Gpu::replay, true}}, {60, {Gpu::idle}}, {67, {Gpu::eye}}};
    const std::vector<Stamp> passes{
        {14, {Gpu::game, false, 1}}, {30, {Gpu::game, false, 2}}, {45, {Gpu::replay, true, 1}},
        {5, {Gpu::game, false, 9}}, {90, {Gpu::replay, true, 9}}};   // written in another frame
    double game[4]{}, second[4]{};
    const auto p = attribute(frame, passes, 1000, [&](bool two, uint16_t pass, double ms) { (two ? second : game)[pass] += ms; });
    CHECK(same(p.all, 57));
    CHECK(same(p.ms[size_t(Gpu::idle)], 13));
    CHECK(same(p.ms[size_t(Gpu::game)], 25));
    CHECK(same(p.ms[size_t(Gpu::replay)], 12));
    CHECK(same(p.ms[size_t(Gpu::warp)], 3) && same(p.ms[size_t(Gpu::cabin)], 2) && same(p.ms[size_t(Gpu::eye)], 2));
    CHECK(same(p.busy(), 44));
    CHECK(p.odd == 2);
    CHECK(same(game[1], 4) && same(game[2], 5) && same(game[0], 16));
    CHECK(same(second[1], 5) && same(second[0], 7));
    std::vector<Stamp> none;
    CHECK(same(attribute(none, passes, 1000, [](bool, uint16_t, double) {}).all, 0));

    std::vector<Row> rows(100);
    for (int i = 0; i < 100; ++i) { rows[i].interval = i; rows[i].gpu.ms[size_t(Gpu::game)] = 2; rows[i].cpu[size_t(Cpu::wait)] = i < 90 ? 0.f : 3.f; }
    const auto line = summary(rows);
    CHECK(line == "GPU: busy 0.00/0.00, game 2.00/2.00 | CPU: frame 50.00/95.00, wait 0.00/3.00");
    if (line != "GPU: busy 0.00/0.00, game 2.00/2.00 | CPU: frame 50.00/95.00, wait 0.00/3.00") std::cout << line << "\n";
}

static void callClock() {
    CallClock c;
    c.add(100, 50);
    std::thread([&] { c.add(300, 0); c.add(10, 200); }).join();
    auto s = c.take();
    CHECK(same(s.own, 410) && same(s.second, 250) && s.n == 3 && same(s.busiestOwn, 310) && same(s.busiestSecond, 200));
    c.add(7, 1);
    s = c.take();
    CHECK(same(s.own, 7) && same(s.second, 1) && s.n == 1);
}

// How busy the PC was.
static void load() {
    const uint64_t a[3]{1000, 4000, 500}, b[3]{1600, 5000, 750}, none[3]{};
    auto s = Load::share(a, b);
    CHECK(std::abs(s.pc - 40) < 1e-3 && std::abs(s.own - 25) < 1e-3);
    s = Load::share(none, b);                       // the first look has nothing before it
    CHECK(s.pc == 0 && s.own == 0);
    s = Load::share(b, b);
    CHECK(s.pc == 0 && s.own == 0);
    const uint64_t late[3]{2700, 6000, 750};        // the clocks of the CPUs are not read at one moment
    s = Load::share(b, late);
    CHECK(s.pc == 0 && s.own == 0);
    Load l;
    s = l.take();
    CHECK(s.pc == 0 && s.own == 0);
    const auto end = GetTickCount64() + 400;
    while (GetTickCount64() < end) {}               // one CPU of this program
    s = l.take();
    const double one = 100. / std::max(1ul, GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
    CHECK(s.own > one * .3 && s.own < one * 1.8 && s.pc > one * .3 && s.pc <= 100);
}

static std::vector<std::string> said;

static void device() {
    ComPtr<IDXGIFactory4> factory;
    HR(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)));
    ComPtr<IDXGIAdapter> warp;
    HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    ComPtr<ID3D12Debug> debug;
    const bool checked = SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)));
    if (checked) debug->EnableDebugLayer();
    ComPtr<ID3D12Device> d;
    HR(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&d)));
    ComPtr<ID3D12InfoQueue> info;
    if (checked) d.As(&info);
    D3D12_COMMAND_QUEUE_DESC qd{D3D12_COMMAND_LIST_TYPE_DIRECT};
    ComPtr<ID3D12CommandQueue> q, other;
    HR(d->CreateCommandQueue(&qd, IID_PPV_ARGS(&q)));
    HR(d->CreateCommandQueue(&qd, IID_PPV_ARGS(&other)));
    D3D12_HEAP_PROPERTIES local{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC t{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, 1024, 1024, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
    ComPtr<ID3D12Resource> target;
    HR(d->CreateCommittedResource(&local, D3D12_HEAP_FLAG_NONE, &t, D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(&target)));
    D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
    ComPtr<ID3D12DescriptorHeap> views;
    HR(d->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&views)));
    const auto rtv = views->GetCPUDescriptorHandleForHeapStart();
    d->CreateRenderTargetView(target.Get(), nullptr, rtv);
    ComPtr<ID3D12Fence> fence;
    HR(d->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
    struct Work { ComPtr<ID3D12CommandAllocator> a; ComPtr<ID3D12GraphicsCommandList> l; } work[3][3];
    for (auto& f : work) for (auto& w : f) {
        HR(d->CreateCommandAllocator(qd.Type, IID_PPV_ARGS(&w.a)));
        HR(d->CreateCommandList(0, qd.Type, w.a.Get(), nullptr, IID_PPV_ARGS(&w.l)));
        HR(w.l->Close());
    }
    const auto execute = [](ID3D12CommandQueue* to, UINT n, ID3D12CommandList* const* lists) { to->ExecuteCommandLists(n, lists); };
    const auto write = [](ID3D12GraphicsCommandList* l, ID3D12QueryHeap* h, D3D12_QUERY_TYPE type, UINT i) { l->EndQuery(h, type, i); };
    const int shader = 0, compute = 0, late = 0;
    wchar_t here[MAX_PATH]{};
    GetModuleFileNameW(nullptr, here, MAX_PATH);
    const auto folder = std::filesystem::path(here).parent_path() / L"frame-cost-test";
    std::filesystem::remove_all(folder);
    for (uint64_t n = 1; n <= 40; ++n) {
        auto& f = work[n % 3];
        if (n > 3 && fence->GetCompletedValue() < n - 3) HR(fence->SetEventOnCompletion(n - 3, nullptr));
        cpu(Cpu::present);   // before the first frame: nothing to measure yet
        for (int i = 0; i < 3; ++i) { HR(f[i].a->Reset()); HR(f[i].l->Reset(f[i].a.Get(), nullptr)); meter.again(f[i].l.Get()); }
        meter.again(&shader);   // never submitted
        const float colour[4]{.1f, .2f, .3f, 1};
        // The game's list and its copy: one target pass, then a compute pass.
        List state;
        const D3D12_VIEWPORT whole{0, 0, 1280, 720, 0, 1};
        viewport(state, 1, &whole);
        for (int i = 0; i < 6; ++i) f[0].l->ClearRenderTargetView(rtv, colour, 0, nullptr);
        for (int i = 0; i < 6; ++i) f[1].l->ClearRenderTargetView(rtv, colour, 0, nullptr);
        bind(write, state, f[0].l.Get(), f[1].l.Get(), &shader);
        state.drew = true;
        bind(write, state, f[0].l.Get(), f[1].l.Get(), &compute);   // ends "Scene"
        state.drew = true;
        f[0].l->ClearRenderTargetView(rtv, colour, 0, nullptr);
        pass(write, state, f[0].l.Get(), f[1].l.Get());             // ends "Lights"
        HR(f[0].l->Close());
        HR(f[1].l->Close());
        ID3D12CommandList* game[]{f[0].l.Get()};
        submit(execute, q.Get(), 1, game, Gpu::game);
        cpu(Cpu::game);
        ID3D12CommandList* second[]{f[1].l.Get()};
        submit(execute, q.Get(), 1, second, Gpu::replay);
        {
            const Scope left{Gpu::eye};
            f[2].l->ClearRenderTargetView(rtv, colour, 0, nullptr);
            mark(f[2].l.Get(), Gpu::warp);
            f[2].l->ClearRenderTargetView(rtv, colour, 0, nullptr);
            HR(f[2].l->Close());
            ID3D12CommandList* eye[]{f[2].l.Get()};
            submit(execute, q.Get(), 1, eye, current);
        }
        cpu(Cpu::left);
        HR(q->Signal(fence.Get(), n));
        meter.frame(d.Get(), q.Get(), L"unused\\", [](const char* line) { said.push_back(line); });
        if (n == 1) { // the names come while the game loads, after the meter's first call here
            meter.pipeline(&shader, "Scene", false);
            meter.pipeline(&compute, "Lights", true);
            meter.pipeline(&late, "", false);
        }
        CHECK(current == Gpu::other);
    }
    HR(fence->SetEventOnCompletion(40, nullptr));
    submit(execute, other.Get(), 0, nullptr, Gpu::game);
    meter.close();
    CHECK(said.size() == 1 && said[0] == "measuring");
    int frames = 0, named = 0, calls = 0;
    double before = 0;
    for (const auto& e : std::filesystem::directory_iterator(folder)) {
        std::ifstream in(e.path());
        std::string line;
        std::getline(in, line);
        if (line.starts_with("# start_ns=")) std::getline(in, line);
        const bool passes = e.path().stem().string().ends_with("-passes"), submits = e.path().stem().string().ends_with("-passes-submits");
        if (submits) CHECK(line == "frame\tn\tpart\tlists\tcalled\tbegin\tend\tagain");
        while (std::getline(in, line)) {
            if (submits) {
                unsigned frame = 0, n = 0, lists = 0;
                char part[32]{};
                double called = 0, begin = 0, end = 0, again = 0;
                CHECK(sscanf_s(line.c_str(), "%u\t%u\t%31[^\t]\t%u\t%lf\t%lf\t%lf\t%lf", &frame, &n, part, unsigned(sizeof(part)), &lists, &called, &begin, &end, &again) == 8);
                // One after the other on the GPU, none before it was called; its list comes again three frames later, when it is done.
                CHECK(n == unsigned(calls % 3) && lists == 1 && std::string(part) == (n == 0 ? "game" : n == 1 ? "second eye" : "eye rest"));
                CHECK(called > 0 && begin > called - .05 && end >= begin && begin >= before - .001 && again > end - .05);
                before = end;
                ++calls;
                continue;
            }
            if (passes) { named += line.find("\tScene 1280x720\t") != line.npos || line.find("\tLights\t") != line.npos; continue; }
            ++frames;
            std::vector<double> v;
            std::istringstream cells(line);
            for (std::string cell; std::getline(cells, cell, '\t');) v.push_back(atof(cell.c_str()));
            CHECK(v.size() == 15 + gpuCount + cpuCount);
            if (v.size() != 15 + gpuCount + cpuCount) break;
            CHECK(v[13 + gpuCount + cpuCount] >= 0 && v[13 + gpuCount + cpuCount] <= 100 && v[14 + gpuCount + cpuCount] >= 0 && v[14 + gpuCount + cpuCount] <= 100);
            CHECK(v[4] == 3 && v[5] == 0 && v[6] == 0);
            CHECK(v[7 + size_t(Gpu::game)] > 0 && v[7 + size_t(Gpu::replay)] > 0 && v[7 + size_t(Gpu::warp)] > 0 && v[7 + size_t(Gpu::eye)] > 0);
            double sum = 0;
            for (size_t i = 0; i < gpuCount; ++i) sum += v[7 + i];
            CHECK(std::abs(sum - v[3]) < .02);
        }
    }
    CHECK(frames >= 30 && frames <= 39);
    CHECK(named >= 60);
    CHECK(calls == 3 * frames);
    if (info) {
        const auto n = info->GetNumStoredMessages();
        for (UINT64 i = 0; i < n; ++i) {
            SIZE_T size = 0;
            info->GetMessage(i, nullptr, &size);
            std::vector<char> m(size);
            auto* x = reinterpret_cast<D3D12_MESSAGE*>(m.data());
            if (SUCCEEDED(info->GetMessage(i, x, &size)) && (x->Severity == D3D12_MESSAGE_SEVERITY_ERROR || x->Severity == D3D12_MESSAGE_SEVERITY_CORRUPTION)) {
                std::cout << "FAIL debug layer: " << x->pDescription << "\n";
                ++failed;
            }
        }
    }
    std::cout << "frames " << frames << ", named passes " << named << ", debug layer " << checked << "\n";
    q.Reset();
}

// Who asks for it, and where a recorded headset check keeps it.
static void asked(const std::filesystem::path& beside) {
    const struct { const wchar_t *cost, *record; int level; bool by; } table[] = {
        {nullptr, nullptr, 0, false}, {nullptr, L"0", 0, false}, {nullptr, L"1", 1, true}, {L"0", L"1", 0, false},
        {L"1", nullptr, 1, false}, {L"2", L"1", 2, false}, {L"9", L"1", 0, false}};
    for (const auto& t : table) {
        SetEnvironmentVariableW(L"AC6VR_FRAME_COST", t.cost);
        SetEnvironmentVariableW(L"AC6VR_HMD_RECORD", t.record);
        const auto r = ask();
        CHECK(r.level == t.level && r.byRecord == t.by);
    }
    SetEnvironmentVariableW(L"AC6VR_HMD_RECORD", nullptr);
    const auto at = beside / L"frame-cost-record";
    std::filesystem::remove_all(at);
    std::filesystem::create_directories(at / L"hmd-20261225-221129-4321");     // another run's
    const std::wstring folder = at.wstring() + L"\\";
    CHECK(recordFolder(folder, 321).empty());
    std::ofstream(at / L"hmd-20261225-221130-321") << "a file, no folder";
    CHECK(recordFolder(folder, 321).empty());
    std::filesystem::create_directories(at / L"hmd-20261225-221131-321");
    CHECK(recordFolder(folder, 321) == folder + L"hmd-20261225-221131-321\\");
    CHECK(recordFolder(folder + L"nowhere\\", 321).empty());
}

int main() {
    wchar_t here[MAX_PATH]{};
    GetModuleFileNameW(nullptr, here, MAX_PATH);
    asked(std::filesystem::path(here).parent_path());
    SetEnvironmentVariableW(L"AC6VR_FRAME_COST", L"2");
    SetEnvironmentVariableW(L"AC6VR_FRAME_COST_OUT", (std::filesystem::path(here).parent_path() / L"frame-cost-test").c_str());
    parts();
    callClock();
    load();
    device();
    std::cout << (failed ? "FAILED\n" : "PASS frame cost\n");
    return failed != 0;
}
