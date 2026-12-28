// src/present_core.hpp: which core it takes on different PCs, and that it leaves nothing behind in this process.
#include "present_core.hpp"
#include <iostream>
#include <set>
using namespace ac6::presentcore;

int failed = 0;
void check(bool ok, const char* what) { if (!ok) { std::cout << "FAIL " << what << "\n"; ++failed; } }

// fast cores of two CPUs each, then slow ones of one CPU
std::vector<Cpu> pc(int fast, int slow, int halves = 2) {
    std::vector<Cpu> v;
    for (int c = 0; c < fast; ++c) for (int h = 0; h < halves; ++h) v.push_back({ULONG(256 + v.size()), uint8_t(c * halves), uint8_t(slow ? 1 : 0), 0, 0, false});
    for (int c = 0; c < slow; ++c) v.push_back({ULONG(256 + v.size()), uint8_t(v.size()), 0, 0, 0, false});
    return v;
}

int main() {
    {   // 8 fast, 8 slow, 24 CPUs: the PC of the measurements
        const auto all = pc(8, 8);
        const auto c = choose(all);
        check(c.own == std::vector<ULONG>{256 + 14, 256 + 15}, "both halves of the last fast core");
        check(c.others.size() == 22, "every other CPU for the rest");
        std::set<ULONG> seen(c.own.begin(), c.own.end());
        seen.insert(c.others.begin(), c.others.end());
        check(seen.size() == all.size(), "nothing twice, nothing lost");
    }
    check(choose(pc(8, 0)).own == std::vector<ULONG>{256 + 14, 256 + 15}, "8 equal cores");
    check(choose(pc(8, 0, 1)).own == std::vector<ULONG>{256 + 7}, "cores of one CPU");
    check(!choose(pc(4, 0)), "4 cores: left alone");
    check(!choose(pc(4, 8)), "4 fast cores beside slow ones: left alone");
    check(!choose({}), "nothing known: left alone");
    {
        auto all = pc(8, 8);
        all[14].taken = all[15].taken = true;
        const auto c = choose(all);
        check(c.own == std::vector<ULONG>{256 + 12, 256 + 13}, "a core of another program is not taken");
        check(c.others.size() == 20, "nor given to the rest");
    }
    {   // two halves of eight cores, each with its own cache
        auto all = pc(16, 0);
        for (size_t i = 16; i < 32; ++i) all[i].cache = 16;
        check(choose(all).own == std::vector<ULONG>{256 + 14, 256 + 15}, "beside the first core's cache");
        check(choose(all).others.size() == 30, "the other half stays open");
    }
    {   // this PC, this process
        const auto sets = [] {
            ULONG n = 0;
            GetProcessDefaultCpuSets(GetCurrentProcess(), nullptr, 0, &n);
            ULONG t = 0;
            GetThreadSelectedCpuSets(GetCurrentThread(), nullptr, 0, &t);
            return std::pair{n, t};
        };
        const auto before = sets();
        const auto choice = choose(read());
        Keeper k;
        const bool did = k.step(true);
        check(did == bool(choice), "on when there is a core to take");
        if (did) {
            check(sets() == std::pair{ULONG(choice.others.size()), ULONG(choice.own.size())}, "both wishes are set");
            check(!k.step(true), "nothing to do the second time");
            check(k.step(false) && !k.active(), "off again");
        }
        check(sets() == before, "nothing stays");
        check(!k.step(false), "off twice");
    }
    std::cout << (failed ? "FAILED\n" : "PASS present core\n");
    return failed != 0;
}
