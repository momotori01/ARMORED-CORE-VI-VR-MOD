#pragma once
// AC TEST input plan (AC6VR_TEST_PAD_PLAN), 2026-12-22. After the reviewed
// left/right trial, a short scripted sequence of keyboard keys and game-local
// pad states, each held for a fixed time. The workstream that asks for it
// writes the bindings into the plan (boost, long holds, backwards, R3, the
// right stick ...); the harness only plays it back, logs every step and stops
// at the first focus or idle refusal. Pure parsing and timing: no Windows.
//
//   step;step;...        at most 32 steps, 10..5000 ms each, 20000 ms in all
//   key:NAME[+NAME]:MS   DirectInput keys held (W A S D Q E R F G C V X Z SPACE
//                        LSHIFT RSHIFT LCONTROL LALT TAB UP DOWN LEFT RIGHT, or 0xNN)
//   pad:FIELD[,FIELD]:MS game-local pad. btn=A|B|X|Y|LB|RB|LS|RS|UP|DOWN|LEFT|RIGHT|START|BACK
//                        or btn=0xNNNN; lx= ly= rx= ry= -32768..32767; lt= rt= 0..255
//   mouse:FIELD[,FIELD]:MS game-local mouse, background runs only. dx= dy= counts per second
//                        (-20000..20000, dy>0 = towards the user), btn=L|R|M,
//                        keys=NAME[+NAME] held at the same time (move while the camera turns)
//   wait:MS              neutral (no keys, centred pad, still mouse)
#include <array>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string_view>

namespace ac6::padplan {

struct Pad {
    uint16_t buttons{};
    int16_t lx{}, ly{}, rx{}, ry{};
    uint8_t lt{}, rt{};
    [[nodiscard]] bool neutral() const noexcept { return !buttons && !lx && !ly && !rx && !ry && !lt && !rt; }
};
struct Mouse {
    int32_t dx{}, dy{};  // counts per second
    uint8_t buttons{};   // bit 0 left, 1 right, 2 middle
    [[nodiscard]] bool neutral() const noexcept { return !dx && !dy && !buttons; }
};
enum class Kind : uint8_t { wait, key, pad, mouse };
struct Step {
    Kind kind{Kind::wait};
    std::array<uint8_t, 4> keys{};  // DIK codes, 0 = none
    Pad pad{};
    Mouse mouse{};
    uint32_t ms{};
};
constexpr size_t maxSteps = 32;
constexpr uint32_t minMs = 10, maxMs = 5000, maxTotal = 20000;

struct Plan {
    std::array<Step, maxSteps> steps{};
    size_t count{};
    uint32_t total{};
};

namespace detail {
inline bool eq(std::string_view a, const char* b) noexcept { return a == std::string_view(b); }
inline std::optional<long> number(std::string_view s) noexcept {
    long v{};
    int base = 10;
    bool neg = false;
    if (!s.empty() && s[0] == '-') { neg = true; s.remove_prefix(1); }
    if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { base = 16; s.remove_prefix(2); }
    if (s.empty()) return {};
    const auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v, base);
    if (ec != std::errc{} || p != s.data() + s.size()) return {};
    return neg ? -v : v;
}
inline uint8_t key(std::string_view n) noexcept {
    struct K { const char* name; uint8_t code; };
    static constexpr K table[] = {
        {"W", 0x11}, {"A", 0x1E}, {"S", 0x1F}, {"D", 0x20}, {"Q", 0x10}, {"E", 0x12}, {"R", 0x13},
        {"F", 0x21}, {"G", 0x22}, {"C", 0x2E}, {"V", 0x2F}, {"X", 0x2D}, {"Z", 0x2C},
        {"SPACE", 0x39}, {"LSHIFT", 0x2A}, {"RSHIFT", 0x36}, {"LCONTROL", 0x1D}, {"LALT", 0x38},
        {"TAB", 0x0F}, {"UP", 0xC8}, {"DOWN", 0xD0}, {"LEFT", 0xCB}, {"RIGHT", 0xCD},
    };
    for (const auto& k : table)
        if (eq(n, k.name)) return k.code;
    if (const auto v = number(n); v && n.size() > 2 && *v > 0 && *v < 0x100) return uint8_t(*v);
    return 0;
}
inline std::string_view take(std::string_view& s, char sep) noexcept;
// NAME[+NAME]: at least one, at most as many as a step holds.
inline bool keyList(std::string_view text, std::array<uint8_t, 4>& keys) noexcept {
    size_t n = 0;
    while (!text.empty()) {
        const auto code = key(take(text, '+'));
        if (!code || n == keys.size()) return false;
        keys[n++] = code;
    }
    return n != 0;
}
inline uint16_t button(std::string_view n) noexcept {
    struct B { const char* name; uint16_t bit; };
    static constexpr B table[] = {
        {"UP", 0x0001}, {"DOWN", 0x0002}, {"LEFT", 0x0004}, {"RIGHT", 0x0008}, {"START", 0x0010},
        {"BACK", 0x0020}, {"LS", 0x0040}, {"RS", 0x0080}, {"LB", 0x0100}, {"RB", 0x0200},
        {"A", 0x1000}, {"B", 0x2000}, {"X", 0x4000}, {"Y", 0x8000},
    };
    for (const auto& b : table)
        if (eq(n, b.name)) return b.bit;
    return 0;
}
// Splits off the text before `sep`; the rest stays in `s`.
inline std::string_view take(std::string_view& s, char sep) noexcept {
    const auto at = s.find(sep);
    const auto head = s.substr(0, at);
    s = at == std::string_view::npos ? std::string_view{} : s.substr(at + 1);
    return head;
}
inline bool padField(std::string_view f, Pad& pad) noexcept {
    const auto at = f.find('=');
    if (at == std::string_view::npos) return false;
    const auto name = f.substr(0, at);
    auto value = f.substr(at + 1);
    if (eq(name, "btn")) {
        if (const auto v = number(value); v && value.size() > 2) {
            if (*v < 0 || *v > 0xFFFF) return false;
            pad.buttons = uint16_t(*v);
            return true;
        }
        while (!value.empty()) {
            const auto bit = button(take(value, '|'));
            if (!bit) return false;
            pad.buttons |= bit;
        }
        return pad.buttons != 0;
    }
    const auto v = number(value);
    if (!v) return false;
    if (eq(name, "lt") || eq(name, "rt")) {
        if (*v < 0 || *v > 255) return false;
        (eq(name, "lt") ? pad.lt : pad.rt) = uint8_t(*v);
        return true;
    }
    if (*v < -32768 || *v > 32767) return false;
    if (eq(name, "lx")) pad.lx = int16_t(*v);
    else if (eq(name, "ly")) pad.ly = int16_t(*v);
    else if (eq(name, "rx")) pad.rx = int16_t(*v);
    else if (eq(name, "ry")) pad.ry = int16_t(*v);
    else return false;
    return true;
}
inline bool mouseField(std::string_view f, Mouse& mouse) noexcept {
    const auto at = f.find('=');
    if (at == std::string_view::npos) return false;
    const auto name = f.substr(0, at);
    auto value = f.substr(at + 1);
    if (eq(name, "btn")) {
        while (!value.empty()) {
            const auto b = take(value, '|');
            const uint8_t bit = eq(b, "L") ? 1 : eq(b, "R") ? 2 : eq(b, "M") ? 4 : 0;
            if (!bit) return false;
            mouse.buttons |= bit;
        }
        return mouse.buttons != 0;
    }
    const auto v = number(value);
    if (!v || *v < -20000 || *v > 20000) return false;
    if (eq(name, "dx")) mouse.dx = int32_t(*v);
    else if (eq(name, "dy")) mouse.dy = int32_t(*v);
    else return false;
    return true;
}
}  // namespace detail

// nullopt: empty or invalid text (the whole plan is refused, nothing plays).
[[nodiscard]] inline std::optional<Plan> parse(std::string_view text) noexcept {
    Plan plan;
    while (!text.empty()) {
        auto item = detail::take(text, ';');
        if (item.empty()) continue;
        if (plan.count == maxSteps) return {};
        Step step;
        const auto kind = detail::take(item, ':');
        std::string_view body, ms;
        if (detail::eq(kind, "wait")) {
            ms = item;
        } else {
            body = detail::take(item, ':');
            ms = item;
        }
        const auto length = detail::number(ms);
        if (!length || *length < long(minMs) || *length > long(maxMs)) return {};
        step.ms = uint32_t(*length);
        if (detail::eq(kind, "wait")) {
            step.kind = Kind::wait;
        } else if (detail::eq(kind, "key")) {
            step.kind = Kind::key;
            if (!detail::keyList(body, step.keys)) return {};
        } else if (detail::eq(kind, "pad")) {
            step.kind = Kind::pad;
            while (!body.empty())
                if (!detail::padField(detail::take(body, ','), step.pad)) return {};
            if (step.pad.neutral()) return {};
        } else if (detail::eq(kind, "mouse")) {
            step.kind = Kind::mouse;
            while (!body.empty()) {
                const auto field = detail::take(body, ',');
                if (field.substr(0, 5) == "keys=") {
                    if (step.keys[0] || !detail::keyList(field.substr(5), step.keys)) return {};
                } else if (!detail::mouseField(field, step.mouse)) return {};
            }
            if (step.mouse.neutral()) return {};
        } else {
            return {};
        }
        plan.total += step.ms;
        if (plan.total > maxTotal) return {};
        plan.steps[plan.count++] = step;
    }
    if (!plan.count) return {};
    return plan;
}

// Playback clock. start() once; at(now) gives the step index in effect, or
// count when the plan has ended.
class Player {
public:
    explicit Player(const Plan& p) noexcept : plan_(p) {}
    void start(uint64_t now) noexcept { begin_ = now; started_ = true; }
    [[nodiscard]] bool started() const noexcept { return started_; }
    [[nodiscard]] size_t at(uint64_t now) const noexcept {
        if (!started_ || now < begin_) return plan_.count;
        uint64_t t = now - begin_;
        for (size_t i = 0; i < plan_.count; ++i) {
            if (t < plan_.steps[i].ms) return i;
            t -= plan_.steps[i].ms;
        }
        return plan_.count;
    }
    [[nodiscard]] bool finished(uint64_t now) const noexcept { return started_ && at(now) == plan_.count; }
    [[nodiscard]] const Plan& plan() const noexcept { return plan_; }
private:
    Plan plan_;
    uint64_t begin_{};
    bool started_{};
};

// Whole counts for each read of a mouse step moving at a steady speed. The fraction
// carries over to the next read; a stall longer than 100 ms is not caught up.
class MouseFeed {
public:
    struct Counts { int32_t x{}, y{}; };
    [[nodiscard]] Counts read(size_t step, const Mouse& m, uint64_t us) noexcept {
        if (step != step_ || us < last_) {
            step_ = step;
            last_ = us;
            restX_ = restY_ = 0;
            return {};
        }
        const auto dt = int64_t(us - last_ > 100000 ? 100000 : us - last_);
        last_ = us;
        restX_ += m.dx * dt;
        restY_ += m.dy * dt;
        const Counts c{int32_t(restX_ / 1000000), int32_t(restY_ / 1000000)};
        restX_ -= int64_t(c.x) * 1000000;
        restY_ -= int64_t(c.y) * 1000000;
        return c;
    }
private:
    size_t step_{SIZE_MAX};
    uint64_t last_{};
    int64_t restX_{}, restY_{};
};

[[nodiscard]] inline const char* name(Kind k) noexcept {
    return k == Kind::key ? "key" : k == Kind::pad ? "pad" : k == Kind::mouse ? "mouse" : "wait";
}

}  // namespace ac6::padplan
