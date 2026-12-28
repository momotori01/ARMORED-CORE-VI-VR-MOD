// signal_once_test
// AC6VR_SIGNAL_ONCE (src/present_lean.hpp): the held fence signals of a frame are sent one behind the other, and of several for one
// fence only those are sent that still say something. Here: made-up frames of signals, with and without the leaving out. Each fence
// has to end at the same value and to have reached the same highest value - that is all a waiter can see of signals that follow each
// other with nothing between them. No device, no window.
#include "present_lean.hpp"
#include <cstdio>
#include <map>
#include <random>
#include <utility>
using namespace ac6;

struct Held { const void* q; const void* f; uint64_t v; };
struct Fence { uint64_t now{}, most{}; size_t sent{}; };
using Fences = std::map<std::pair<const void*, const void*>, Fence>;
static int bad;
static void check(bool ok, const char* what) { if (!ok) { ++bad; printf("FAIL %s\n", what); } }

static Fences send(const std::vector<Held>& held, const std::vector<uint8_t>* skip) {
    Fences all;
    for (size_t i = 0; i < held.size(); ++i) {
        if (skip && (*skip)[i]) continue;
        Fence& f = all[{held[i].q, held[i].f}];
        f.now = held[i].v;
        if (f.now > f.most) f.most = f.now;
        ++f.sent;
    }
    return all;
}
static void compare(const std::vector<Held>& held, const char* what) {
    std::vector<uint8_t> skip{1, 1, 1};   // what was in it before does not count
    const size_t left = lean::needless(held, skip);
    check(skip.size() == held.size(), what);
    size_t kept = 0;
    for (const uint8_t s : skip) kept += !s;
    check(kept == left, what);
    const Fences plain = send(held, nullptr), once = send(held, &skip);
    check(plain.size() == once.size(), what);   // no fence goes without a signal
    for (const auto& [key, f] : plain) {
        const auto it = once.find(key);
        if (it == once.end()) { check(false, what); continue; }
        check(it->second.now == f.now, what);
        check(it->second.most == f.most, what);
    }
}

int main() {
    static_assert(lean::chosen({-1, false}, 0) && lean::chosen({1, false}, 3000) && !lean::chosen({0, false}, 0));
    static_assert(lean::chosen({1, true}, 0) && !lean::chosen({1, true}, 3000) && lean::chosen({1, true}, 6000));
    int q1{}, q2{}, f[24]{};
    {   // one fence, rising: only the last
        const std::vector<Held> held{{&q1, &f[0], 5}, {&q1, &f[0], 6}, {&q1, &f[0], 9}};
        std::vector<uint8_t> skip;
        check(lean::needless(held, skip) == 1 && skip[0] && skip[1] && !skip[2], "rising: the last one alone");
    }
    {   // a lower value is never left out, nor the higher one before it
        const std::vector<Held> held{{&q1, &f[0], 5}, {&q1, &f[0], 3}, {&q1, &f[0], 4}};
        std::vector<uint8_t> skip;
        check(lean::needless(held, skip) == 2 && !skip[0] && skip[1] && !skip[2], "falling: 5 and 4 are sent");
    }
    {   // two fences and two queues do not stand for each other
        const std::vector<Held> held{{&q1, &f[0], 1}, {&q1, &f[1], 2}, {&q2, &f[0], 3}, {&q1, &f[0], 1}};
        std::vector<uint8_t> skip;
        check(lean::needless(held, skip) == 3 && skip[0] && !skip[1] && !skip[2] && !skip[3], "fences and queues apart");
    }
    {   // nothing held
        std::vector<uint8_t> skip{1};
        check(lean::needless(std::vector<Held>{}, skip) == 0 && skip.empty(), "nothing held");
    }
    std::mt19937 r(20261223);
    size_t given = 0, sent = 0;
    for (int round = 0; round < 20000; ++round) {
        const int fences = 1 + int(r() % (round % 4 == 0 ? 24 : 4)), n = int(r() % 48);   // 24: more fences than the table keeps
        std::vector<Held> held;
        uint64_t at[24]{};
        for (int i = 0; i < n; ++i) {
            const int k = int(r() % unsigned(fences));
            const unsigned way = r() % 16;
            if (way == 0 && at[k] > 3) at[k] -= 1 + r() % 3;   // a value below the one before
            else if (way > 1) at[k] += 1 + r() % 4;           // way == 1: the same value again
            held.push_back({r() % 8 ? &q1 : &q2, &f[k], at[k]});
        }
        compare(held, "made-up frames");
        std::vector<uint8_t> skip;
        given += held.size();
        sent += lean::needless(held, skip);
    }
    check(sent < given, "something is left out at all");
    printf("signal_once: %zu signals, %zu sent on, %d failures\n", given, sent, bad);
    return bad ? 1 : 0;
}
