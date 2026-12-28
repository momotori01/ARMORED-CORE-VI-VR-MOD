#pragma once
// Test runs only (AC TEST): a script outside asks for one reaction at a time and reads what came of it, so that one run can try
// every way and moment (build/tmp/ws-fit/foes5). It writes only into this box, which is memory of the add-on; the log says where.
//   AC6VR_COOP_REACTION=1
#include "coop_foes_reaction.hpp"
#include <cstdio>

namespace ac6::coopfoes {
struct ReactionBox {
    char name[8]{'A', 'C', '6', 'R', 'E', 'A', 'C', 'T'};
    uint32_t size{sizeof(ReactionBox)};
    volatile uint32_t asked{};                                 // 0x0C: another number asks for what is below
    uint64_t chr{}, handle{};                                  // 0x10, 0x18
    float x{}, z{};                                            // 0x20, 0x24: the way the hit goes
    uint32_t way{};                                            // 0x28: Reactions::Way
    volatile uint32_t done{};                                  // 0x2C: `asked` when it is over
    uint32_t state{}, tries{}, result{}, number{}, last{}, thread{};  // 0x30 to 0x44
    int32_t kind{};                                            // 0x48
    uint32_t stages{};                                         // 0x4C: how often the end of an update was seen
    uint64_t given{}, down{};                                  // 0x50, 0x58: GetTickCount64
};
namespace reactiondetail {
inline ReactionBox& box() noexcept { static ReactionBox b; return b; }
// At the end of every enemy's update, on whatever thread that is.
inline void trial() noexcept {
    static std::atomic_flag busy;
    static uint64_t chr;
    static uint32_t seen;
    if (busy.test_and_set(std::memory_order_acquire)) return;
    auto& b = box();
    auto& r = reactions();
    ++b.stages;
    if (chr) {
        const auto is = r.of(chr);
        b.state = uint32_t(is.state); b.tries = is.tries; b.result = is.result; b.number = uint32_t(is.number); b.last = uint32_t(is.last);
        b.kind = is.kind; b.thread = is.thread; b.given = is.given; b.down = is.down;
        if (is.state != Reactions::State::Asked && is.state != Reactions::State::Given) { chr = 0; b.done = seen; }
        r.forget(GetTickCount64());
    } else if (b.asked != seen) {
        seen = b.asked;
        if (r.ask(uintptr_t(b.chr), b.handle, b.x, b.z, b.way <= uint32_t(Reactions::Way::Last) ? Reactions::Way(b.way) : Reactions::Way::Hit)) chr = uintptr_t(b.chr);
        else { b.state = uint32_t(Reactions::State::Refused); b.done = seen; }
    }
    busy.clear(std::memory_order_release);
}
}
inline void attachReactionTrial(void (*say)(const char* text)) {
    wchar_t option[2]{};
    if (GetEnvironmentVariableW(L"AC6VR_COOP_REACTION", option, 2) != 1 || option[0] != L'1') return;
    char line[120];
    if (!installReactions()) return say("Reaction trial: not possible in this run");
    std::snprintf(line, sizeof line, "Reaction trial: box 0x%llx", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(&reactiondetail::box())));
    reactiondetail::hook().trial.store(&reactiondetail::trial, std::memory_order_release);
    say(line);
}
}  // namespace ac6::coopfoes
