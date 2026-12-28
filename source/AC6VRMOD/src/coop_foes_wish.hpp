#pragma once
// What the AI of an enemy asks its body for, on its way from the leader's PC to the same enemy on the others.
// Pure: no game memory, no Steam. docs/coop_game_link.md, chapter 5.
//
//   Wish          one update of its controller: the wanted move and turn, the 40 bytes of requests, and what an AC of a
//                 pilot never has: the number of the attack for each trigger, and the number of a scripted motion.
//   Stand         where it was at the newest moment, what it aimed at, and whether the script lets its AI run.
//   WishRecorder  the leader's side. Every Line repeats the moments of the last while, so that the next one makes up for a
//                 lost one. Nothing is asked for again.
//   WishPlayback  the other side: one step() per update of the enemy there, a little later than it happened. The place goes on
//                 evenly: every Line says when its Stand was, the way back in time covers the pause until the next one, and
//                 for a lost one it goes on as it went.
//
// A press may last one update only, and two PCs do not run at the same rate. As for the ACs of the friends
// (coop_partner_stream.hpp), each is shown exactly once, and a gap between two of them stays one. An attack goes with its
// number: the one that belongs to the press that is shown.
#include "coop_foes_shared.hpp"
#include "coop_partner_aim.hpp"
#include "coop_motion.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <deque>
#include <map>

namespace ac6::coopfoes {
using cooppartner::Aim;

struct Wish {
    static constexpr size_t kTriggers = 32, kNumbers = 34;     // [32], [33]: which way a boost and a turn go
    static constexpr size_t kTriggerWord = 2, kOrderWord = 5;
    static constexpr uint8_t kNoWay = 0xFF;                    // of these two, in every update that no boost and no turn begins in
    static constexpr std::array<uint8_t, kNumbers> none() noexcept { std::array<uint8_t, kNumbers> n{}; n[32] = n[33] = kNoWay; return n; }
    // The controller of an enemy asks for nearly everything anew in each update, so that it counts as pressed for as long as
    // it is asked for. These few it leaves alone: they are pressed in the first update only.
    static constexpr uint64_t kHeld = 1ull << 0 | 1ull << 0x14 | 1ull << 0x16 | 1ull << 0x18 | 1ull << 0x1A | 1ull << 0x34 | 1ull << 0x3B;
    static constexpr std::array<uint64_t, 2> kGoes{1ull << 3 | 1ull << 4, 1ull << 0x2E};  // the requests that have one
    std::array<float, 4> move{}, turn{};
    std::array<std::array<float, 4>, 2> states{};              // the move as its states read it: another one for an AC only
    std::array<uint64_t, 6> bits{};                            // the 40 bytes; the last one, bit 0: `order` is asked for
    std::array<uint8_t, kNumbers> numbers = none();
    int32_t order{};
    bool operator==(const Wish&) const = default;
    [[nodiscard]] bool orders() const noexcept { return bits[kOrderWord] & 1; }
    [[nodiscard]] bool pulls(size_t place) const noexcept { return place < kTriggers && bits[kTriggerWord] >> place & 1; }
    [[nodiscard]] cooppartner::Intent intent() const noexcept {
        cooppartner::Intent i{move, turn, {}};
        std::copy_n(bits.begin(), i.request.size(), i.request.begin());
        return i;
    }
    [[nodiscard]] static Wish of(const cooppartner::Intent& i) noexcept {
        Wish w{i.move, i.turn, {i.move, i.move}};
        std::copy(i.request.begin(), i.request.end(), w.bits.begin());
        return w;
    }
    [[nodiscard]] bool sane() const noexcept {
        for (const auto& v : {move, turn, states[0], states[1]}) for (const float f : v) if (!std::isfinite(f) || std::fabs(f) > 1e6f) return false;
        return bits[kOrderWord] <= 1;
    }
    // Its numbers, where it has any: those of `later` go first.
    void numbersOf(const Wish& later) noexcept {
        for (size_t i = 0; i < kNumbers; ++i) if (i < kTriggers ? later.pulls(i) : later.numbers[i] != kNoWay) numbers[i] = later.numbers[i];
        if (later.orders()) order = later.order;
    }
};
struct Stand {
    std::array<float, 3> at{};                                 // on the map: coopplace::Origin
    float yaw{};
    Aim aim{};
    bool runs{true};                                           // the script lets its AI run
    bool shielded{};                                           // its shield is up (kShieldMarks)
    bool operator==(const Stand&) const = default;
    [[nodiscard]] bool sane() const noexcept {
        for (const float f : {at[0], at[1], at[2], yaw}) if (!std::isfinite(f) || std::fabs(f) > 1e6f) return false;
        return aim.sane();
    }
};
struct WishMoment { uint32_t ms{}; Wish wish; };
// Of one enemy in one datagram.
struct Line {
    Key key;
    bool over{};                                               // the leader flies it no longer: nothing else is in it
    uint32_t first{};                                          // number of the first moment
    std::vector<WishMoment> moments;
    Stand stand;
    uint32_t stood{};                                          // when that was, on the clock of the moments: not before the last of them
};

namespace wishwire {
inline constexpr uint8_t kPacket = 0x5C, kForm = 4;
inline constexpr size_t kMost = 1100, kMoments = 48;           // bytes of a datagram; of one enemy in it
enum Mark : uint16_t { Move = 1, Turn = 2, Word = 4, Numbers = 0x100, Order = 0x200, Fourth = 0x400, States = 0x800, All = 0xFFF };  // Word: six of them; States: they are not as the move

// A number of a direction in 2 bytes, right to a five-hundredth of it.
inline void half(shared::Writer& w, float v) { w.put(uint16_t((std::bit_cast<uint32_t>(v) + 0x8000u) >> 16)); }
[[nodiscard]] inline bool half(shared::Reader& r, float& v) {
    uint16_t h{};
    if (!r.get(h)) return false;
    v = std::bit_cast<float>(uint32_t(h) << 16);
    return true;
}
inline void way(shared::Writer& w, const std::array<float, 4>& v, bool fourth) { for (size_t i = 0; i < (fourth ? 4u : 3u); ++i) half(w, v[i]); }
[[nodiscard]] inline bool way(shared::Reader& r, std::array<float, 4>& v, bool fourth) {
    v[3] = 0;
    for (size_t i = 0; i < (fourth ? 4u : 3u); ++i) if (!half(r, v[i])) return false;
    return true;
}
inline void put(shared::Writer& w, const Aim& a) {
    w.put(uint8_t(unsigned(a.at) | a.seeks << 2 | a.hasShot << 3 | a.hasFlag << 4));
    if (a.at != Aim::At::Ahead) { w.put(a.who); w.put(a.apart); w.put(a.offset); }
    w.put(a.point);
    if (a.hasShot) w.put(a.shot);
    if (a.hasFlag) w.put(a.flag);
}
[[nodiscard]] inline bool get(shared::Reader& r, Aim& a) {
    uint8_t bits{};
    if (!r.get(bits) || bits > 0x1F) return false;
    a.at = Aim::At(bits & 3); a.seeks = bits >> 2 & 1; a.hasShot = bits >> 3 & 1; a.hasFlag = bits >> 4 & 1;
    return (a.at == Aim::At::Ahead || (r.get(a.who) && r.get(a.apart) && r.get(a.offset))) && r.get(a.point) &&
           (!a.hasShot || r.get(a.shot)) && (!a.hasFlag || r.get(a.flag)) && a.sane();
}
// 0: its AI stands still, 1: it runs, 2: over. And 4: Stand::shielded.
inline void put(shared::Writer& w, const Line& l) {
    shared::put(w, l.key);
    w.put(uint8_t(l.over ? 2 : l.stand.runs | l.stand.shielded << 2));
    if (l.over) return;
    w.put(l.stand.at);
    w.put(l.stand.yaw);
    put(w, l.stand.aim);
    w.put(uint8_t(l.moments.size()));
    w.put(l.first);
    w.put(l.moments.front().ms);
    w.put(uint16_t(std::min<uint32_t>(l.stood - std::min(l.stood, l.moments.back().ms), 0xFFFF)));
    WishMoment was{l.moments.front().ms, {}};
    for (const auto& m : l.moments) {
        const auto &is = m.wish, &old = was.wish;
        const bool own = is.states[0] != is.move || is.states[1] != is.move;
        const bool fourth = is.move[3] != 0 || is.turn[3] != 0 || old.move[3] != 0 || old.turn[3] != 0 || (own && (is.states[0][3] != 0 || is.states[1][3] != 0));
        uint16_t marks = uint16_t((is.move != old.move ? Move : 0) | (is.turn != old.turn ? Turn : 0) | (is.numbers != old.numbers ? Numbers : 0) |
                                  (is.order != old.order ? Order : 0) | (fourth ? Fourth : 0) | (own ? States : 0));
        for (size_t i = 0; i < is.bits.size(); ++i) if (is.bits[i] != old.bits[i]) marks |= uint16_t(Word << i);
        w.put(uint16_t(m.ms - was.ms));
        w.put(marks);
        if (marks & Move) way(w, is.move, fourth);
        if (marks & Turn) way(w, is.turn, fourth);
        if (own) for (const auto& v : is.states) way(w, v, fourth);
        for (size_t i = 0; i < is.bits.size(); ++i) if (marks & Word << i) w.put(is.bits[i]);
        if (marks & Numbers) {
            uint8_t n = 0;
            for (size_t i = 0; i < is.numbers.size(); ++i) n += is.numbers[i] != old.numbers[i];
            w.put(n);
            for (size_t i = 0; i < is.numbers.size(); ++i) if (is.numbers[i] != old.numbers[i]) { w.put(uint8_t(i)); w.put(is.numbers[i]); }
        }
        if (marks & Order) w.put(is.order);
        was = m;
    }
}
[[nodiscard]] inline bool get(shared::Reader& r, Line& l) {
    uint8_t runs{}, count{};
    uint16_t since{};
    if (!shared::get(r, l.key) || !r.get(runs) || runs > 5 || runs == 3) return false;
    if (runs == 2) return l.over = true;
    WishMoment m;
    l.stand.runs = runs & 1;
    l.stand.shielded = runs & 4;
    if (!r.get(l.stand.at) || !r.get(l.stand.yaw) || !get(r, l.stand.aim) || !l.stand.sane() || !r.get(count) || !count || count > kMoments ||
        !r.get(l.first) || !l.first || l.first > UINT32_MAX - kMoments || !r.get(m.ms) || !r.get(since)) return false;
    l.moments.reserve(count);
    for (unsigned k = 0; k < count; ++k) {
        uint16_t later{}, marks{};
        if (!r.get(later) || !r.get(marks) || marks > All || (!k && later) || m.ms > UINT32_MAX - later) return false;
        m.ms += later;
        if ((marks & Move) && !way(r, m.wish.move, marks & Fourth)) return false;
        if ((marks & Turn) && !way(r, m.wish.turn, marks & Fourth)) return false;
        for (auto& v : m.wish.states) if (!(marks & States)) v = m.wish.move; else if (!way(r, v, marks & Fourth)) return false;
        for (size_t i = 0; i < m.wish.bits.size(); ++i) if ((marks & Word << i) && !r.get(m.wish.bits[i])) return false;
        if (marks & Numbers) {
            uint8_t n{};
            if (!r.get(n) || n > Wish::kNumbers) return false;
            for (; n; --n) {
                uint8_t place{};
                if (!r.get(place) || place >= Wish::kNumbers || !r.get(m.wish.numbers[place])) return false;
            }
        }
        if ((marks & Order) && !r.get(m.wish.order)) return false;
        if (!m.wish.sane()) return false;
        l.moments.push_back(m);
    }
    if (m.ms > UINT32_MAX - since) return false;
    l.stood = m.ms + since;
    return true;
}
[[nodiscard]] inline std::vector<uint8_t> bytesOf(const Line& l) { shared::Writer w; put(w, l); return std::move(w.bytes); }
// The lines of many enemies in as few datagrams as they need. `round`: which try of the squad it is (CatchUp::round), 0: not known.
[[nodiscard]] inline std::vector<std::vector<uint8_t>> pack(const shared::Head& h, const std::vector<std::vector<uint8_t>>& lines, int32_t round = 0) {
    std::vector<std::vector<uint8_t>> out;
    for (size_t i = 0; i < lines.size();) {
        shared::Writer w;
        shared::begin(w, kPacket, 1, h);
        w.put(kForm);
        w.put(round);
        uint8_t n = 0;
        for (; i < lines.size() && n < 255 && (!n || w.bytes.size() + lines[i].size() <= kMost); ++i, ++n) w.bytes.insert(w.bytes.end(), lines[i].begin(), lines[i].end());
        w.bytes[1] = n;
        out.push_back(std::move(w.bytes));
    }
    return out;
}
struct Packet { shared::Head head; int32_t round{}; std::vector<Line> lines; };
[[nodiscard]] inline std::optional<Packet> decode(std::span<const uint8_t> bytes) {
    if (bytes.size() > kMost) return {};
    shared::Reader r(bytes);
    Packet p;
    uint8_t form{};
    const auto n = shared::open(r, kPacket, 255, p.head);
    if (!n || !r.get(form) || form != kForm || !r.get(p.round) || p.round < 0) return {};
    p.lines.resize(*n);
    for (auto& l : p.lines) if (!get(r, l)) return {};
    return r.empty() ? std::optional(std::move(p)) : std::nullopt;
}
}  // namespace wishwire

// One enemy on the leader's PC.
class WishRecorder {
public:
    static constexpr uint32_t kRepeat = 200;                   // ms that every Line tells again
    static constexpr size_t kMostLine = 1000;                  // bytes
    void add(uint32_t ms, const Wish& w) {
        if (!w.sane()) return;
        if (!kept.empty() && (ms < kept.back().ms || ms - kept.back().ms > 60000)) { first += uint32_t(kept.size()); kept.clear(); }
        kept.push_back({ms, w});
        while (kept.size() > wishwire::kMoments) { kept.pop_front(); ++first; }
    }
    // Nothing: there is nothing new. `repeat`: at least as long as it takes until the next Line but one. `most`: bytes; what
    // is too much goes from the old end, the newest moment is always told. `stood`: when `s` was, 0: with the newest moment.
    [[nodiscard]] std::vector<uint8_t> line(const Key& k, const Stand& s, uint32_t repeat = kRepeat, size_t most = kMostLine, uint32_t stood = 0) {
        const auto end = first + uint32_t(kept.size());
        if (kept.empty() || end == sent || !s.sane()) return {};
        const auto last = kept.back().ms;
        while (kept.size() > 1 && first < sent && last - kept.front().ms > repeat) { kept.pop_front(); ++first; }
        const auto from = [&](size_t n) { return wishwire::bytesOf({k, false, first + uint32_t(n), {kept.begin() + ptrdiff_t(n), kept.end()}, s, std::max(stood, last)}); };
        auto bytes = from(0);
        wanted = bytes.size();
        if (const auto limit = std::min(most, kMostLine); bytes.size() > limit) {
            // Without its oldest moment a line is always shorter: the fewest that have to go are found by halves.
            size_t over = 0, fits = kept.size() - 1;
            bytes = from(fits);
            while (fits - over > 1) {
                const auto n = over + (fits - over) / 2;
                if (auto b = from(n); b.size() <= limit) { fits = n; bytes = std::move(b); } else over = n;
            }
            kept.erase(kept.begin(), kept.begin() + ptrdiff_t(fits));
            first += uint32_t(fits);
        }
        sent = end;
        return bytes;
    }
    [[nodiscard]] size_t wants() const noexcept { return wanted; }  // what the last Line would have taken whole; 0: none yet
private:
    std::deque<WishMoment> kept;
    size_t wanted{};
    uint32_t first{1}, sent{};                                 // the numbers only go up, for as long as the load
};

// One enemy on another PC. One thread, or the caller's lock.
class WishPlayback {
public:
    struct Shown {
        Wish wish;                                             // nothing wanted while `live` is false
        std::optional<Stand> stand;                            // at this moment
        bool live{};
        bool relocated{};
    };
    static constexpr uint32_t kSilence = 400;                  // ms without news until it stands
    static constexpr double kLeast = 25, kLongest = 250, kEvery = 16;  // ms behind the fastest packet; an update of the leader's
    static constexpr double kGoesOn = 120;                     // ms for which it goes on as it went, when the next place is lost
    static constexpr uint64_t kStopped = 300, kOld = 150;      // ms without a step(): what is older than this then has gone by
    static constexpr float kWarp = 12, kFastest = .8f;         // metres; metres per millisecond: a boss went .67 (fit-lead6-2055-boss)
    bool receive(const Line& l, uint64_t now) {
        if (l.over || l.moments.empty()) return false;
        const auto last = l.first + uint32_t(l.moments.size()) - 1;
        const auto stood = std::max(l.stood, l.moments.back().ms);
        if (newest && (last <= newest || l.moments.back().ms < newestMs)) {
            if (last > newest) return false;                   // late or twice: what is missing in between may still be in time
        } else {
            newest = last;
            newestMs = l.moments.back().ms;
            // Between two places that came; one that was lost in between does not count.
            const auto pause = newestAt && stood > newestAt ? double(stood - newestAt) : 0;
            newestAt = std::max(newestAt, stood);
            heard = now;
            measure(double(now) - double(stood), std::min(pause, pausedBefore), now);
            pausedBefore = pause;
        }
        for (uint32_t k = 0; k < l.moments.size(); ++k)
            if (const auto n = l.first + k; n > shownNumber && waiting.size() < 512) waiting.try_emplace(n, l.moments[k]);
        stands.try_emplace(stood, l.stand);
        while (stands.size() > 32) stands.erase(stands.begin());
        return true;
    }
    [[nodiscard]] Shown step(uint64_t now) {
        if (!newest || now > heard + kSilence) {
            waiting.clear();                                   // too old to act on when the leader is heard again
            shownNumber = std::max(shownNumber, newest);
            state = {};
            output = {};
            before = {};
            started = false;
            stepped = 0;
            return {};
        }
        const double previous = clock;
        const bool running = started;
        settle();
        const double t = std::max(clock, double(now) - fastest - behind);
        clock = t;
        // Its updates stood still here, in a film for one, and the leader's went on: not all that it did meanwhile at once.
        if (stepped && now - stepped > kStopped) while (waiting.size() > 1 && double(waiting.begin()->second.ms) + kOld < t) {
            state = waiting.begin()->second.wish;
            output = before = state.bits;
            shownNumber = waiting.begin()->first;
            waiting.erase(waiting.begin());
        }
        stepped = now;
        // `over`: requests that it has been told, or is told in this step, and that have ended since.
        std::array<uint64_t, 6> out{}, over{};
        for (size_t i = 0; i < out.size(); ++i) over[i] = output[i] & ~state.bits[i];
        Wish told;                                             // for the numbers of all that is told in this step
        bool any = false;
        // The newest moment waits until there is one after it: only that one tells a press from a hold.
        while (waiting.size() > 1 && double(waiting.begin()->second.ms) <= t) {
            const auto& [number, m] = *waiting.begin();
            bool lost = false;                                 // the gap between two presses, or an attack before the next one, would not be seen
            for (size_t i = 0; i < out.size(); ++i) lost |= (over[i] & m.wish.bits[i]) != 0;
            for (size_t i = 0; i < Wish::kTriggers; ++i) lost |= any && told.pulls(i) && m.wish.pulls(i) && told.numbers[i] != m.wish.numbers[i];
            lost |= any && told.orders() && m.wish.orders() && told.order != m.wish.order;
            if (lost && t - m.ms < 150) break;
            for (size_t i = 0; i < out.size(); ++i) { out[i] |= m.wish.bits[i]; over[i] |= (output[i] | out[i]) & ~m.wish.bits[i]; }
            told.numbersOf(m.wish);
            told.bits = out;
            before = state.bits;
            state = m.wish;
            shownNumber = number;
            waiting.erase(waiting.begin());
            any = started = true;
        }
        // The same moment again: without what lasted that one moment only, it has been shown.
        if (!any) {
            for (size_t i = 0; i < out.size(); ++i) out[i] = state.bits[i] & ~(waiting.empty() ? 0 : state.bits[i] & ~before[i] & ~waiting.begin()->second.wish.bits[i]);
            told = state;
        }
        output = out;
        Shown s{state, started ? stand(t) : std::nullopt, started};
        s.relocated = running && s.stand && coopmotion::crossed(stands, previous, t, jump);
        s.wish.bits = out;
        s.wish.numbers = told.numbers;
        s.wish.order = s.wish.orders() ? told.order : 0;
        for (size_t i = 0; i < Wish::kTriggers; ++i) if (!s.wish.pulls(i)) s.wish.numbers[i] = 0;
        for (size_t i = 0; i < 2; ++i) if (!(out[0] & Wish::kGoes[i])) s.wish.numbers[Wish::kTriggers + i] = Wish::kNoWay;
        return s;
    }
    [[nodiscard]] double delay() const noexcept { return behind; }
    [[nodiscard]] uint64_t since() const noexcept { return heard; }  // the last news
    // What the newest one said, whether or not it has been shown.
    [[nodiscard]] std::optional<Stand> latest() const { return stands.empty() ? std::nullopt : std::optional(std::prev(stands.end())->second); }
private:
    std::map<uint32_t, WishMoment> waiting;
    std::map<uint32_t, Stand> stands;                          // by the time of the leader
    Wish state;                                                // the last moment that was taken
    std::array<uint64_t, 6> output{}, before{};                // what it was told last; the moment before `state`
    uint32_t newest{}, newestMs{}, newestAt{}, shownNumber{};
    uint64_t heard{}, stepped{};
    double pausedBefore{};
    double clock{}, fastest{}, behind{kLeast};
    struct Window { uint64_t since{}; double least{}, most{}, pause{}; bool any{}; };
    Window window, old;
    bool started{};

    // Own clock minus the leader's at arrival: the least of the last seconds is the way without a queue.
    void measure(double lag, double pause, uint64_t now) {
        if (!window.any || now - window.since > 3000) { old = window; window = {now, lag, lag, pause, true}; }
        window.pause = std::max(window.pause, pause);
        window.least = std::min(window.least, lag);
        window.most = std::max(window.most, lag);
    }
    void settle() {
        const double least = old.any ? std::min(old.least, window.least) : window.least;
        const double most = old.any ? std::max(old.most, window.most) : window.most;
        const double pause = old.any ? std::max(old.pause, window.pause) : window.pause;
        const double want = std::clamp(most - least + pause + kEvery, kLeast, kLongest);
        if (!started) { fastest = least; behind = want; clock = 0; return; }
        coopmotion::pace(fastest, behind, least, want, kLeast, kLongest);
    }
    [[nodiscard]] static bool jump(const Stand& a, const Stand& b, uint32_t dt) {
        return std::hypot(b.at[0] - a.at[0], b.at[1] - a.at[1], b.at[2] - a.at[2]) > kWarp + kFastest * float(dt);
    }
    [[nodiscard]] std::optional<Stand> stand(double t) const {
        if (stands.empty()) return {};
        const auto next = t > stands.rbegin()->first ? stands.end() : stands.lower_bound(uint32_t(std::max(0., std::ceil(t))));
        if (next == stands.end()) {
            const auto last = std::prev(next);
            Stand s = last->second;
            if (stands.size() < 2 || !s.runs) return s;
            const auto& [t0, a] = *std::prev(last);
            const float apart = float(last->first - t0), on = float(std::min(t - last->first, kGoesOn)) / apart;
            if (!a.runs || apart > 400 || std::hypot(s.at[0] - a.at[0], s.at[1] - a.at[1], s.at[2] - a.at[2]) > kFastest * apart) return s;
            for (size_t i = 0; i < 3; ++i) s.at[i] += (last->second.at[i] - a.at[i]) * on;
            return s.sane() ? s : last->second;
        }
        if (next == stands.begin()) return next->second;
        const auto& [t0, a] = *std::prev(next);
        const auto& [t1, b] = *next;
        // Further than anything goes: it has been put there. Not through what is in between.
        if (jump(a, b, t1 - t0)) return t < t1 ? a : b;
        const float k = std::clamp(float((t - t0) / double(t1 - t0)), 0.f, 1.f);
        Stand s = a;
        for (size_t i = 0; i < 3; ++i) s.at[i] += (b.at[i] - a.at[i]) * k;
        s.yaw += std::remainder(b.yaw - a.yaw, 6.2831853f) * k;
        s.aim = a.aim.towards(b.aim, k);
        return s;
    }
};
}  // namespace ac6::coopfoes
