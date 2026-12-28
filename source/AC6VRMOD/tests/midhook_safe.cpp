// Hooks go in and out while other threads run through the very bytes that change, and allocate all the time.
// Before 41t (upstream's midhook.cpp) a thread stopped between the two moved instructions went on in the middle of
// the new jump, and a thread stopped inside the allocator left the hook waiting for its lock for good.
#include "midhook.h"
#include "log.h"
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <thread>
#include <vector>

namespace {
std::atomic<long long> seen{};
void handler(ervr::MidHookRegs*, void*) { seen.fetch_add(1, std::memory_order_relaxed); }
}

int main(int argc, char**) {
    // mov rax,rcx / top: add rax,1 / add rax,1 / dec edx / jnz top / ret -- the two adds, 4 bytes each, are the hook point.
    const uint8_t code[] = {0x48, 0x89, 0xC8, 0x48, 0x83, 0xC0, 0x01, 0x48, 0x83, 0xC0, 0x01, 0xFF, 0xCA, 0x75, 0xF4, 0xC3};
    auto* page = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (!page) return 2;
    memcpy(page, code, sizeof(code));
    FlushInstructionCache(GetCurrentProcess(), page, sizeof(code));
    const auto run = reinterpret_cast<long long (*)(long long, int)>(page);
    if (run(5, 3) != 11) return 3;

    std::atomic<bool> stop{};
    std::atomic<int> wrong{};
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i) threads.emplace_back([&] {
        while (!stop) if (run(7, 1000) != 2007) ++wrong;
    });
    for (int i = 0; i < 4; ++i) threads.emplace_back([&] {
        while (!stop) for (size_t n = 16; n < 4096; n *= 2) delete[] new char[n];
    });
    const auto begin = GetTickCount64();
    int rounds = 0;
    // Four seconds, or as long as five rounds take on a busy machine.
    for (ULONGLONG t; t = GetTickCount64() - begin, !wrong && (t < (argc > 1 ? 20000u : 4000u) || rounds < 5 && t < 60000u);) {
        void* h = ervr::MidHookInstall(page + 3, &handler, nullptr);
        if (!h) { stop = true; wrong = 1; break; }
        Sleep(1);
        ervr::MidHookRemove(h);
        ++rounds;
    }
    stop = true;
    for (auto& t : threads) t.join();
    std::printf("midhook: %d rounds, %lld calls, %d wrong\n", rounds, seen.load(), wrong.load());
    return wrong || rounds < 5 || !seen ? 1 : 0;
}
