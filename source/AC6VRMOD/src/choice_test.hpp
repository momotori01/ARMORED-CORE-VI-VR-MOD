#pragma once
// Background test runs only (AC6VR_TEST_CHOICE, docs/choice_window.md): the question of mission 2020 in any sortie, once more
// some seconds after each answer. On the game's thread, in the update of the own AC, as a script does it.
#include "choice_pad.hpp"
#include <cstdio>

namespace ac6::choice {
class Tester {
public:
    using Open = void (*)(void*, int32_t kind);                    // 0x140D21850: a window out of what stands beside the answer
    struct Plan {
        unsigned every{};                                          // ms from an answer to the next question
        int32_t left{}, right{};                                   // the texts of the answers
        unsigned times{};
        // "MS,LEFT,RIGHT,TIMES"
        [[nodiscard]] static std::optional<Plan> parse(const char* text) noexcept {
            Plan p;
            char tail{};
            if (std::sscanf(text, "%u,%d,%d,%u%c", &p.every, &p.left, &p.right, &p.times, &tail) != 4 ||
                p.every < 1000 || p.every > 60000 || p.left < 1 || p.right < 1 || !p.times || p.times > 40) return {};
            return p;
        }
    };
    struct Event { unsigned number{}; int32_t answer{-1}; bool opened{}, answered{}; };
    explicit Tester(Plan plan) noexcept : plan(plan) {}
    [[nodiscard]] static Open gameOpen(const mem::Memory& m) noexcept {
        constexpr uint32_t at = 0xD21850;
        constexpr mem::Signature code[]{
            {at, 12, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B}},
            {at + 0xC, 7, {0x1D, 0xCF, 0x3C, 0x0F, 0x04, 0x8B, 0xFA}},
            {at + 0x18, 4, {0x48, 0x8B, 0x5B, 0x18}},
            {at + 0x21, 7, {0x48, 0x81, 0xC3, 0x9C, 0x01, 0x00, 0x00}},
        };
        if (!mem::supported(m)) return nullptr;
        for (const auto& c : code) if (!mem::matches(m, c)) return nullptr;
        return reinterpret_cast<Open>(m.base() + at);
    }
    template <class F> [[nodiscard]] Event step(const mem::Memory& m, uint64_t ms, F&& open) {
        const auto menus = mem::ptr(m, m.base() + rva::Menus);
        const auto windows = menus ? mem::ptr(m, menus + off::Windows) : 0;
        int32_t kind{}, answer{};
        if (!windows || !mem::get(m, menus + off::Kind, kind) || !mem::get(m, windows + off::Answer, answer)) { from = 0; return {}; }
        if (asks) {
            if (kind == kQuestion && answer == -1) return {};
            // Answered. The script puts the window away (0x140D830D0).
            if (kind == kQuestion && !mem::put(m, menus + off::Kind, int32_t{0})) return {};
            asks = false;
            from = ms;
            return {done, answer, false, true};
        }
        if (kind || done >= plan.times) { from = kind ? 0 : from; return {}; }
        if (!from) from = ms;
        if (ms - from < plan.every) return {};
        // As command 17 with (13, -1, left, right, 2) makes it.
        if (!mem::put(m, windows + 0x19C, int32_t{-1}) || !mem::put(m, windows + 0x1A0, plan.left) || !mem::put(m, windows + 0x1A4, plan.right) ||
            !mem::put(m, windows + 0x1AC, uint8_t{1}) || !mem::put(m, menus + 0x204, int32_t{1})) return {};
        open(kQuestion);
        asks = true;
        return {++done, -1, true, false};
    }
private:
    Plan plan;
    uint64_t from{};
    unsigned done{};
    bool asks{};
};
} // namespace ac6::choice
