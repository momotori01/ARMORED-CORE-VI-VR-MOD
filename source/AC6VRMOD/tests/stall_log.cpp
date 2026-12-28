// src/stall_log.hpp: the lines about a frame that took too long, and the recorder on a real queue whose wait is let go late.
#include "stall_log.hpp"
#include <chrono>
#include <iostream>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <string>
#include <vector>

using namespace ac6::stall;
using Microsoft::WRL::ComPtr;
static int failed;
#define CHECK(x) do { if (!(x)) { std::cout << "FAIL " << __LINE__ << ": " #x "\n"; ++failed; } } while (0)

int main() {
    const int a = 0, b = 0, fence = 0;
    std::vector<Note> notes;
    const auto add = [&](long long at, Kind k, const void* q, bool main, uint64_t v, uint64_t done) {
        notes.push_back({at, q, &fence, v, done, 7, k, false, main});
    };
    add(1000, Kind::submit, &a, true, 1, 0);
    add(1100, Kind::wait, &a, true, 40, 12);
    for (int i = 0; i < 30; ++i) { add(1200 + i * 10, Kind::submit, &b, false, 1, 0); add(1205 + i * 10, Kind::signal, &b, false, uint64_t(11 + i), 0); }
    add(9000, Kind::held, &a, true, 5, 4);
    const auto lines = tell(notes, 1000, .01);
    CHECK(lines.size() == 4);
    CHECK(lines[1].find("waits for") != std::string::npos && lines[1].find("= 40, reached 12") != std::string::npos);
    CHECK(lines[2].find("30 submissions, 30 signals") != std::string::npos && lines[2].find("= 40") != std::string::npos);
    CHECK(lines[3].find("held back") != std::string::npos);
    notes.clear();
    for (int i = 0; i < 300; ++i) add(1000 + i, i % 2 ? Kind::wait : Kind::cpuWait, &a, true, 1, 0);
    CHECK(tell(notes, 1000, .01).size() == 71);
    CHECK(tell({}, 0, 1).empty());

    // On the software device: a queue waits for another's signal that comes 120 ms late.
    ComPtr<IDXGIFactory4> factory; ComPtr<IDXGIAdapter> warp; ComPtr<ID3D12Device> device;
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory))) || FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) ||
        FAILED(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)))) { std::puts("no software device"); return 1; }
    ComPtr<ID3D12Fence> f;
    CHECK(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&f))));
    std::vector<std::string> said;
    const auto say = [&](const char* s) { said.emplace_back(s); };
    auto& r = recorder();
    using Clock = std::chrono::steady_clock;
    const auto from = Clock::now();
    r.present(say);
    const auto begun = Clock::now();
    r.note(Kind::submit, &a, true, nullptr, 1, false);
    r.note(Kind::wait, &a, true, f.Get(), 3, false);
    Sleep(120);
    r.note(Kind::signal, &b, false, f.Get(), 3, false);
    f->Signal(3);
    Sleep(30);
    const auto ends = Clock::now();
    r.present(say);
    const auto over = Clock::now();
    std::string all;
    for (const auto& s : said) all += s + "\n";
    // However slow the PC is at the moment: as long as it really was. The text has a tenth of a ms.
    const auto ms = [](auto d) { return std::chrono::duration<double, std::milli>(d).count(); };
    const std::string first = "a frame of ";
    CHECK(said.size() >= 5 && !all.find(first));
    const double told = all.find(first) ? 0 : std::strtod(all.c_str() + first.size(), nullptr);
    CHECK(told >= ms(ends - begun) - .1 && told <= ms(over - from) + .1 && told >= 120);
    CHECK(all.find("the main queue's wait") != std::string::npos && all.find("is over now") != std::string::npos);
    CHECK(all.find("reached 0") != std::string::npos);
    said.clear();
    Sleep(5);
    r.present(say);
    CHECK(said.empty());   // a usual frame says nothing
    if (failed) std::puts(all.c_str()); else std::puts("stall_log ok");
    return failed;
}
