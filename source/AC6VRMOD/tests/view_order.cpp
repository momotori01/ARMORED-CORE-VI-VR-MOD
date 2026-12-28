// src/view_order.hpp gives std::sort and std::unique's list, and how long both take.
#include "view_order.hpp"
#include <chrono>
#include <iostream>
#include <random>
using ac6::views::View;

int main() {
    std::mt19937_64 rnd(7);
    int failed = 0;
    const auto check = [&](std::vector<View> v, const char* what) {
        auto want = v;
        std::sort(want.begin(), want.end());
        want.erase(std::unique(want.begin(), want.end()), want.end());
        ac6::views::sortUnique(v);
        if (v != want) { std::cout << "FAIL " << what << " " << v.size() << " " << want.size() << "\n"; ++failed; }
    };
    const auto frame = [&](size_t n, uint64_t base, uint64_t span, size_t repeat) { // a frame's part of the ring, 256 bytes apart
        std::vector<View> v;
        for (size_t i = 0; i < n; ++i) {
            const uint64_t k = i / repeat;
            v.push_back({base + (k * 768 + (rnd() % 3) * 256) % span, uint32_t(256 << (k % 5))});
        }
        std::shuffle(v.begin(), v.end(), rnd);
        return v;
    };
    check({}, "nothing");
    check({{5, 1}}, "one");
    for (int i = 0; i < 200; ++i) check(frame(rnd() % 20000, 0x2e0400000ull + rnd() % 4096 * 16, 1 + rnd() % (512u << 20), 1 + rnd() % 4), "frame");
    check(std::vector<View>(5000, {0x2e0400000ull, 256}), "all the same");
    for (int i = 0; i < 50; ++i) { // any addresses and sizes at all
        std::vector<View> v(3000);
        for (auto& x : v) x = {rnd() >> (rnd() % 60), uint32_t(rnd() >> (32 + rnd() % 30))};
        check(v, "anything");
    }
    for (int i = 0; i < 400; ++i) { // the edges: how many bits differ, and where they lie, in the address and in the size
        const int up = int(rnd() % 64), low = int(rnd() % 64), sizeUp = int(rnd() % 33), sizeLow = int(rnd() % 32);
        const uint64_t base = rnd(), vary = (up ? ~uint64_t{0} >> (64 - up) : 0) << low >> (low > 40 ? low - 40 : 0);
        const uint32_t size = uint32_t(rnd()), sizeVary = uint32_t((uint64_t{1} << sizeUp) - 1) << sizeLow;
        std::vector<View> v(256 + rnd() % 3000);
        for (auto& x : v) x = {base ^ (rnd() & rnd() & vary), size ^ (uint32_t(rnd()) & sizeVary)};
        check(v, "edges");
    }
    for (const uint64_t base : {uint64_t{0}, ~uint64_t{0} - 4095}) { // both ends of the numbers
        std::vector<View> v(4096);
        for (size_t i = 0; i < v.size(); ++i) v[i] = {base + rnd() % 4096, i % 2 ? 0u : ~0u};
        check(v, "ends");
    }
    { // as a fight makes them: views of 256 bytes and more beside copies of 64 bytes and more, 16 apart
        auto v = frame(9000, 0x2e0400000ull, 96u << 20, 2);
        for (int i = 0; i < 6000; ++i) v.push_back({0x2e0400000ull + rnd() % (6u << 20) * 16, uint32_t(64 + rnd() % 1008 * 4)});
        std::shuffle(v.begin(), v.end(), rnd);
        check(v, "views and copies");
    }
    check({}, "nothing again");
    double plain = 0, fast = 0;
    for (int i = 0; i < 100; ++i) {
        auto a = frame(9000, 0x2e0400000ull, 64u << 20, 2);
        for (int k = 0; k < 6000; ++k) a.push_back({0x2e0400000ull + rnd() % (4u << 20) * 16, uint32_t(64 + rnd() % 1008 * 4)});
        std::shuffle(a.begin(), a.end(), rnd);
        auto b = a;
        const auto t0 = std::chrono::steady_clock::now();
        std::sort(a.begin(), a.end());
        a.erase(std::unique(a.begin(), a.end()), a.end());
        const auto t1 = std::chrono::steady_clock::now();
        ac6::views::sortUnique(b);
        const auto t2 = std::chrono::steady_clock::now();
        plain += std::chrono::duration<double, std::milli>(t1 - t0).count();
        fast += std::chrono::duration<double, std::milli>(t2 - t1).count();
        if (a != b) ++failed;
    }
    std::cout << "15000 views: std::sort " << plain / 100 << " ms, digits " << fast / 100 << " ms\n";
    std::cout << (failed ? "FAILED\n" : "PASS view order\n");
    return failed != 0;
}
