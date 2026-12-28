// src/view_list.hpp: no view is lost or comes twice, each comes with its frame, and what it costs beside the shared array.
#include "view_list.hpp"
#include <algorithm>
#include <barrier>
#include <chrono>
#include <iostream>
#include <thread>
using ac6::views::Lists;
using View = Lists::View;

int failed = 0;
void check(bool ok, const char* what) { if (!ok) { std::cout << "FAIL " << what << "\n"; ++failed; } }

// As replay_stereo.cpp has it.
struct Shared {
    struct Entry { uint64_t va; uint32_t size; uint64_t handle; uint32_t tid; };
    std::vector<Entry> all = std::vector<Entry>(65536);
    std::atomic<long> made{};
    std::atomic<int> n{};
    void add(uint64_t at, uint32_t bytes) {
        made.fetch_add(1, std::memory_order_relaxed);
        const int i = n.fetch_add(1, std::memory_order_relaxed);
        if (i < 65536) all[size_t(i)] = {at, bytes, at, 0};
    }
};

template <class Sink>
double nsPerView(Sink& sink, int threads, int each) {
    std::atomic<int> ready{};
    std::atomic<bool> go{};
    std::vector<double> ns(size_t(threads), 0.);
    std::vector<std::thread> t;
    for (int k = 0; k < threads; ++k) t.emplace_back([&, k] {
        sink.add(0, 0);   // its list is made
        ready.fetch_add(1);
        while (!go.load()) {}
        const auto from = std::chrono::steady_clock::now();
        volatile uint32_t work = 0;
        for (int i = 0; i < each; ++i) { sink.add(uint64_t(k) << 32 | uint32_t(i), 256); for (int w = 0; w < 100; ++w) work = work + 1; }
        ns[size_t(k)] = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - from).count() / each;
    });
    while (ready.load() < threads) {}
    go = true;
    for (auto& x : t) x.join();
    double sum = 0;
    for (double x : ns) sum += x;
    return sum / threads;
}

int main() {
    {   // on unless told otherwise, and only when the second eye wants the views
        using namespace ac6::views;
        SetEnvironmentVariableW(L"AC6VR_VIEW_LISTS", nullptr);
        check(ac6::light::own(L"AC6VR_VIEW_LISTS", 1).value < 0 && !apart(), "as kFirst says from the start, and not before the first present");
        SetEnvironmentVariableW(L"AC6VR_VIEW_LISTS", L"1");   // off from the start since 42h: asked for here, before the first look at it
        check(requested() && !own().turns && !apart(), "asked for: on");
        check(!step(5000, false) && !apart() && step(5000, true) && apart() && step(8000, true) && !step(8000, false) && !apart(), "only when they are wanted");
        way.lists->add(1, 256);
        way.lists->submitted();
        way.lists->drop();
        std::vector<View> v;
        check(way.lists->take(v) == 0 && v.empty(), "dropped");
    }
    {   // which frame a view belongs to
        Lists l;
        std::vector<View> v;
        l.add(1, 256); l.submitted(); l.add(2, 256); l.submitted(); l.add(3, 512);
        check(l.take(v) == 1, "one stays");
        check(v == std::vector<View>{{1, 256}, {2, 256}}, "views after the last submission wait");
        v.clear();
        l.take(v);
        check(v.empty(), "and still wait while nothing is submitted");
        l.add(4, 256); l.submitted();
        check(l.take(v) == 0, "nothing stays");
        check(v == std::vector<View>{{3, 512}, {4, 256}}, "they come with the next frame");
        v.clear();
        l.take(v);
        check(v.empty(), "once");
    }
    {   // the order in which they were made, over all threads; looking takes nothing away
        Lists l;
        std::vector<View> v, seen, want;
        std::barrier turn(1 + 3);
        std::vector<std::thread> t;
        for (int k = 0; k < 3; ++k) t.emplace_back([&, k] {
            for (int i = 0; i < 300; ++i) { if (i % 3 == k) l.add(uint64_t(i), 256); turn.arrive_and_wait(); }
        });
        for (int i = 0; i < 300; ++i) { turn.arrive_and_wait(); if (i == 199) l.submitted(); }
        for (auto& x : t) x.join();
        const auto look = [&](uint64_t at, uint32_t bytes) { seen.push_back({at, bytes}); return true; };
        for (int i = 0; i < 300; ++i) want.push_back({uint64_t(i), 256});
        l.peek(look);   // the main thread submits while the next view is already on its way: 200 of them or 201
        check(seen.size() >= 200 && seen.size() <= 201 && std::equal(seen.begin(), seen.end(), want.begin()), "in the order of their making");
        seen.clear();
        l.peek(look);
        check(seen.size() >= 200, "they stay");
        l.submitted();
        seen.clear();
        l.peek(look);
        check(seen == want, "all of them");
        int asked = 0;
        l.peek([&](uint64_t, uint32_t) { return ++asked < 7; });
        check(asked == 7, "until told to stop");
        check(l.take(v) == 0 && v.size() == 300, "and are taken once");
        seen.clear();
        l.peek(look);
        check(seen.empty(), "nothing left to see");
    }
    {   // nobody empties them: it ends, and goes on as soon as somebody does
        Lists l;
        for (uint32_t i = 0; i < Lists::room + Lists::restRoom + 5000; ++i) l.add(i, 256);
        l.submitted();
        std::vector<View> v;
        l.take(v);
        check(v.size() == Lists::room + Lists::restRoom, "full");
        size_t seen = 0;
        for (uint32_t i = 0; i < Lists::room + 10; ++i) l.add(i, 256);
        l.submitted();
        l.peek([&](uint64_t at, uint32_t) { return at == seen++; });
        check(seen == Lists::room + 10, "the rest in its turn");
        v.clear();
        l.take(v);
        check(v.size() == Lists::room + 10, "and again");
    }
    {   // more than a thread's room: the rest takes the slow way
        Lists l;
        for (uint32_t i = 0; i < Lists::room + 1000; ++i) l.add(i, 256);
        l.submitted();
        std::vector<View> v;
        l.take(v);
        std::sort(v.begin(), v.end());
        bool all = v.size() == Lists::room + 1000;
        for (size_t i = 0; all && i < v.size(); ++i) all = v[i].first == i;
        check(all && l.slow() == 1000, "a full list");
    }
    {   // twelve threads and the presenting one, all at once
        Lists l;
        constexpr int threads = 12;
        constexpr uint32_t each = Lists::room / 2, rounds = 40;   // a list never fills, even when nobody empties it
        std::barrier start(threads + 1), end(threads + 1);
        std::atomic<int> running{};
        std::vector<std::thread> t;
        for (int k = 0; k < threads; ++k) t.emplace_back([&, k] {
            for (uint32_t round = 0; round < rounds; ++round) {
                start.arrive_and_wait();
                for (uint32_t i = 0; i < each; ++i) { l.add(uint64_t(k) << 32 | (round * each + i), 256); if (i % 512 == 0) l.submitted(); }
                running.fetch_sub(1);
                end.arrive_and_wait();
            }
        });
        std::vector<View> v;
        for (uint32_t round = 0; round < rounds; ++round) {
            running = threads;
            start.arrive_and_wait();
            while (running.load()) { l.take(v); std::this_thread::yield(); }
            l.submitted();
            check(l.take(v) == 0, "a round leaves nothing");
            end.arrive_and_wait();
        }
        for (auto& x : t) x.join();
        check(l.slow() == 0, "nobody went the slow way");
        std::sort(v.begin(), v.end());
        const bool twice = std::adjacent_find(v.begin(), v.end()) != v.end();
        check(!twice, "no view twice");
        check(v.size() == size_t(threads) * each * rounds, "no view lost");
    }
    {   // a session: eleven new threads for each of a hundred sorties, one that stays
        Lists l;
        std::vector<View> v;
        l.add(1, 256);
        for (uint64_t sortie = 1; sortie <= 100; ++sortie) {
            std::vector<std::thread> t;
            for (uint64_t k = 0; k < 11; ++k) t.emplace_back([&, k] { for (uint64_t i = 0; i < 1000; ++i) l.add(sortie << 32 | k << 16 | i, 256); });
            for (auto& x : t) x.join();
            l.add(sortie << 32 | 99 << 16, 256);
            if (sortie % 3) continue;            // some of it is still there when the next ones begin
            l.submitted();
            l.take(v);
        }
        l.submitted();
        l.take(v);
        std::sort(v.begin(), v.end());
        check(std::adjacent_find(v.begin(), v.end()) == v.end() && v.size() == 1 + 100 * (11 * 1000 + 1), "a hundred sorties, nothing lost");
        check(l.threads() == 1101 && l.slow() == 0, "the lists of ended threads are used again");
    }
    for (int threads : {1, 4, 11}) {
        Lists own;
        Shared shared;
        const double none = [&] { struct { void add(uint64_t, uint32_t) {} } nothing; return nsPerView(nothing, threads, 4000); }();
        const double a = nsPerView(shared, threads, 4000), b = nsPerView(own, threads, 4000);
        std::cout << threads << " threads: shared array " << a - none << " ns a view, own lists " << b - none << " ns\n";
    }
    std::cout << (failed ? "FAILED\n" : "PASS view list\n");
    return failed != 0;
}
