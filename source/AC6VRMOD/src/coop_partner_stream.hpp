#pragma once
// The requests of a pilot (cooppartner::Intent) on their way to that pilot's AC on the other PCs.
// Pure: no game memory, no Steam. docs/coop_game_link.md chapter 4.
//
//   Moment    what the own controller asked for in one update of the game, with its time.
//   Place     in which mission and where the AC was at the newest moment of a packet, its AP and its traced arms. The receiver corrects the drift with it.
//             And what the pilot aims at, the rounds, the strain, and the switch for the lock on friends.
//   Recorder  the sending side: one add() per update, about 30 packets a second. A packet repeats the moments of
//             the last 200 ms, so that the next ones make up for lost ones. Nothing is sent again on request.
//   Playback  the receiving side: one step() per update of the other AC, a little later than it happened.
//
// Some requests last a single update (a boost does), and the two PCs do not run at the same rate. Playback shows
// each of them exactly once: updates are merged without losing a press or the gap between two presses, and an
// update that is shown twice does not repeat a press that was over after it.
#include "coop_partner_aim.hpp"
#include "coop_motion.hpp"
#include "coop_partner_arms.hpp"
#include "coop_partner_native.hpp"
#include <algorithm>
#include <cstring>
#include <deque>
#include <map>

namespace ac6::cooppartner {
struct Moment {
    uint32_t ms{};
    Intent intent;
};
struct Place {
    std::array<float, 3> at{};                                 // on the map, not as it stands in memory (coop_origin.hpp)
    float yaw{};
    int32_t ap{}, full{}, mission{};                           // the number of GameMan+0x1C
    Arms arms{};
    uint32_t ally{};                                           // allylock::Word
    Strain strain{};
    Aim aim{};
    Rounds rounds{};
    uint8_t stance{};                                          // 0 not known, 1 walks freely, 2 as with the fixed lock (Stance)
    uint8_t standby{255};                                      // shot down: how far the reboot standby is, 0 to 100. 255: not shot down
    std::array<uint8_t, 2> hands{255, 255};                    // the weapon in the right and the left hand (coopstores::Hands). 255: not known
    uint8_t counts{255};                                       // the aim point counts (coop_partner_sight.hpp), 0 or 1. 255: not known
    std::array<uint8_t, 7> none{};                             // kept free: 0
    bool operator==(const Place&) const = default;
    [[nodiscard]] bool sane() const noexcept {
        for (const float f : {at[0], at[1], at[2], yaw}) if (!std::isfinite(f) || std::fabs(f) > 1e6f) return false;
        return arms.sane() && strain.sane() && aim.sane() && rounds.sane() && stance <= 2 && (standby <= 100 || standby == 255) &&
               (hands[0] < 32 || hands[0] == 255) && (hands[1] < 32 || hands[1] == 255) && (counts <= 1 || counts == 255) && none == std::array<uint8_t, 7>{} && full >= 0 && ap >= 0 && ap <= full && full < 10000000;
    }
};

static_assert(sizeof(Place) == 176 && std::is_trivially_copyable_v<Place>);

namespace motion {
inline constexpr size_t kMost = 1100, kMoments = 64;           // one datagram
inline constexpr uint32_t kRepeat = 200, kEvery = 33;          // ms
inline constexpr uint8_t kVersion = 5;
class Writer {
public:
    std::vector<uint8_t> bytes;
    template<class T> void put(const T& v) {
        const auto at = bytes.size();
        bytes.resize(at + sizeof v);
        std::memcpy(bytes.data() + at, &v, sizeof v);
    }
};
class Reader {
public:
    explicit Reader(std::span<const uint8_t> b) : left(b) {}
    template<class T> bool get(T& v) {
        if (left.size() < sizeof v) return false;
        std::memcpy(&v, left.data(), sizeof v);
        left = left.subspan(sizeof v);
        return true;
    }
    [[nodiscard]] bool empty() const noexcept { return left.empty(); }
private:
    std::span<const uint8_t> left;
};
struct Packet {
    uint32_t first{};                                          // number of the first moment
    std::vector<Moment> moments;
    Place place;
};
// The first moment whole, of the others what changed: bit 0 the move, 1 the turn, 2 to 6 the words of the requests, 7 what is
// pressed: a byte with a bit for each of its words that is not 0, and those.
[[nodiscard]] inline std::vector<uint8_t> encode(const Packet& p) {
    Writer w;
    w.put(kVersion);
    w.put(uint8_t(p.moments.size()));
    w.put(p.first);
    w.put(p.moments.front().ms);
    w.put(p.place);
    const Moment* before = nullptr;
    for (const auto& m : p.moments) {
        uint8_t changed = before ? 0 : 0x7F;
        if (before) {
            changed |= before->intent.move != m.intent.move ? 1 : 0;
            changed |= before->intent.turn != m.intent.turn ? 2 : 0;
            for (size_t i = 0; i < m.intent.request.size(); ++i) changed |= before->intent.request[i] != m.intent.request[i] ? uint8_t(4u << i) : uint8_t(0);
        }
        if (m.intent.press != (before ? before->intent.press : std::array<uint64_t, 5>{})) changed |= 0x80;
        w.put(uint16_t(before ? m.ms - before->ms : 0));
        w.put(changed);
        if (changed & 1) w.put(m.intent.move);
        if (changed & 2) w.put(m.intent.turn);
        for (size_t i = 0; i < m.intent.request.size(); ++i) if (changed & (4u << i)) w.put(m.intent.request[i]);
        if (changed & 0x80) {
            uint8_t words = 0;
            for (size_t i = 0; i < m.intent.press.size(); ++i) words |= uint8_t((m.intent.press[i] != 0) << i);
            w.put(words);
            for (const auto word : m.intent.press) if (word) w.put(word);
        }
        before = &m;
    }
    return std::move(w.bytes);
}
[[nodiscard]] inline std::optional<Packet> decode(std::span<const uint8_t> bytes) {
    Reader r(bytes);
    Packet p;
    uint8_t version{}, count{};
    Moment m;
    if (bytes.size() > kMost || !r.get(version) || version != kVersion || !r.get(count) || !count || count > kMoments ||
        !r.get(p.first) || !r.get(m.ms) || !r.get(p.place) || !p.place.sane() || p.first > UINT32_MAX - kMoments) return {};
    for (unsigned k = 0; k < count; ++k) {
        uint16_t later{};
        uint8_t changed{};
        if (!r.get(later) || !r.get(changed) || (!k && ((changed & 0x7F) != 0x7F || later)) || m.ms > UINT32_MAX - later) return {};
        m.ms += later;
        if ((changed & 1) && !r.get(m.intent.move)) return {};
        if ((changed & 2) && !r.get(m.intent.turn)) return {};
        for (size_t i = 0; i < m.intent.request.size(); ++i) if ((changed & (4u << i)) && !r.get(m.intent.request[i])) return {};
        if (changed & 0x80) {
            uint8_t words{};
            if (!r.get(words) || words > 0x1F) return {};
            for (size_t i = 0; i < m.intent.press.size(); ++i) { m.intent.press[i] = 0; if ((words >> i & 1) && !r.get(m.intent.press[i])) return {}; }
        }
        if (!m.intent.sane()) return {};
        p.moments.push_back(m);
    }
    return r.empty() ? std::optional(std::move(p)) : std::nullopt;
}
}  // namespace motion

// The sending PC, one for all receivers. add() where the own controller has just been updated.
class Recorder {
public:
    void add(uint32_t ms, const Intent& i) {
        if (!i.sane()) return;
        if (!kept.empty() && (ms < kept.back().ms || ms - kept.back().ms > 60000)) clear();
        kept.push_back({ms, i});
        while (kept.size() > motion::kMoments) { kept.pop_front(); ++first; }
    }
    // A packet when it is time for one.
    [[nodiscard]] std::optional<std::vector<uint8_t>> packet(const Place& now) {
        if (kept.empty() || !now.sane()) return {};
        const auto last = kept.back().ms;
        const auto end = first + uint32_t(kept.size());
        if (sent && (end == sent || last - sentAt < motion::kEvery)) return {};
        while (kept.size() > 1 && first < sent && last - kept.front().ms > motion::kRepeat) { kept.pop_front(); ++first; }
        for (;;) {
            motion::Packet p{first, {kept.begin(), kept.end()}, now};
            // A step of more than a minute never gets here, add() starts over before that.
            auto bytes = motion::encode(p);
            if (bytes.size() > motion::kMost && kept.size() > 1) { kept.pop_front(); ++first; continue; }
            sent = end;
            sentAt = last;
            return bytes;
        }
    }
    // A new sortie or a new connection. The numbers go on, so that nothing old fits.
    void clear() { first += uint32_t(kept.size()); kept.clear(); }
private:
    std::deque<Moment> kept;
    uint32_t first{1}, sent{}, sentAt{};
};

// One other pilot on the receiving PC. One thread, or the caller's lock.
class Playback {
public:
    struct Shown {
        Intent intent;                                         // nothing wanted while `live` is false: the AC stands
        std::optional<Place> place;                            // where the AC was at this moment
        bool live{};
        bool relocated{};                                      // crossed a discontinuity on the sender's timeline
    };
    static constexpr uint32_t kSilence = 300;                  // ms without news until the AC stands
    static constexpr double kLeast = 25, kLongest = 200;       // ms behind the fastest packet
    static constexpr float kWarp = 12, kFastest = .25f;         // metres; metres per millisecond
    // For the log (coop_record.hpp). lost: moments that were in no packet that came; late: packets behind a newer one, or twice.
    struct Count { unsigned packets{}, lost{}, late{}; };
    [[nodiscard]] Count count() const noexcept { return counted; }
    // The own clock minus the sender's, for the fastest packet of the last seconds.
    [[nodiscard]] std::optional<double> lag() const { return newest ? std::optional(old.any ? std::min(old.least, window.least) : window.least) : std::nullopt; }
    bool receive(std::span<const uint8_t> bytes, uint64_t now) {
        auto p = motion::decode(bytes);
        if (!p) return false;
        const auto last = p->first + uint32_t(p->moments.size()) - 1;
        ++counted.packets;
        if (newest && (last <= newest || p->moments.back().ms < newestMs)) {
            ++counted.late;
            // Late or twice. What is missing in between may still be in time.
            if (last > newest) return false;
        } else {
            if (newest && p->first > newest + 1) counted.lost += p->first - newest - 1;
            newest = last;
            newestMs = p->moments.back().ms;
            heard = now;
            measure(double(now) - double(newestMs), now);
        }
        for (uint32_t k = 0; k < p->moments.size(); ++k)
            if (const auto n = p->first + k; n > shownNumber && waiting.size() < 512) waiting.try_emplace(n, p->moments[k]);
        places.try_emplace(p->moments.back().ms, p->place);
        while (places.size() > 32) places.erase(places.begin());
        return true;
    }
    [[nodiscard]] Shown step(uint64_t now) {
        if (!newest || now > heard + kSilence) {
            // Whatever is still here is too old to act on when the pilot is heard again.
            waiting.clear();
            if (newest) shownNumber = std::max(shownNumber, newest);
            state = {};
            output = {};
            before = pressedBefore = {};
            started = false;
            return {};
        }
        const double previous = clock;
        const bool running = started;
        settle();
        const double t = std::max(clock, double(now) - fastest - behind);
        clock = t;
        // `over`: requests that the AC has been told, or is told in this step, and that have ended since.
        std::array<uint64_t, 5> out{}, over{}, press{};
        for (size_t i = 0; i < out.size(); ++i) over[i] = output[i] & ~state.request[i];
        bool any = false;
        // The newest moment waits until there is one after it: only that one tells a press from a hold.
        while (waiting.size() > 1 && double(waiting.begin()->second.ms) <= t) {
            const auto& [number, m] = *waiting.begin();
            bool lost = false;                                 // the gap between two presses would not be seen
            for (size_t i = 0; i < out.size(); ++i) lost |= (over[i] & m.intent.request[i]) != 0;
            if (lost && t - m.ms < 150) break;
            for (size_t i = 0; i < out.size(); ++i) { out[i] |= m.intent.request[i]; over[i] |= (output[i] | out[i]) & ~m.intent.request[i]; }
            before = state.request;
            pressedBefore = state.press;
            state = m.intent;
            for (size_t i = 0; i < press.size(); ++i) press[i] |= state.press[i];
            shownNumber = number;
            waiting.erase(waiting.begin());
            any = started = true;
        }
        // The same moment again: without what lasted that one moment only, it has been shown. Pressed again is only what the
        // pilot's game counted as pressed in two updates running: a gun that is held.
        if (!any) for (size_t i = 0; i < out.size(); ++i) {
            out[i] = state.request[i] & ~(waiting.empty() ? 0 : state.request[i] & ~before[i] & ~waiting.begin()->second.intent.request[i]);
            press[i] = state.press[i] & pressedBefore[i];
        }
        output = out;
        Shown s{state, started ? place(t) : std::nullopt, started};
        s.relocated = running && s.place && coopmotion::crossed(places, previous, t, jump);
        s.intent.request = out;
        s.intent.press = press;
        return s;
    }
    [[nodiscard]] double delay() const noexcept { return behind; }
    // What the newest packet said, whether or not it has been shown.
    [[nodiscard]] std::optional<Place> latest() const { return places.empty() ? std::nullopt : std::optional(std::prev(places.end())->second); }
private:
    std::map<uint32_t, Moment> waiting;
    std::map<uint32_t, Place> places;                          // by the time of the sender
    Intent state;                                              // the last moment that was taken
    std::array<uint64_t, 5> output{}, before{}, pressedBefore{};   // what the AC was told last; the moment before `state`
    uint32_t newest{}, newestMs{}, shownNumber{};
    uint64_t heard{};
    Count counted;
    double clock{}, fastest{}, behind{kLeast};
    struct Window { uint64_t since{}; double least{}, most{}; bool any{}; };
    Window window, old;
    bool started{};

    // Own clock minus the sender's clock at arrival: the least of the last seconds is the way without a queue.
    void measure(double lag, uint64_t now) {
        if (!window.any || now - window.since > 3000) { old = window; window = {now, lag, lag, true}; }
        window.least = std::min(window.least, lag);
        window.most = std::max(window.most, lag);
    }
    void settle() {
        const double least = old.any ? std::min(old.least, window.least) : window.least;
        const double most = old.any ? std::max(old.most, window.most) : window.most;
        const double want = std::clamp(most - least + motion::kEvery, kLeast, kLongest);
        if (!started) { fastest = least; behind = want; clock = 0; return; }
        coopmotion::pace(fastest, behind, least, want, kLeast, kLongest);
    }
    [[nodiscard]] static bool jump(const Place& a, const Place& b, uint32_t dt) {
        return a.mission != b.mission || std::hypot(b.at[0] - a.at[0], b.at[1] - a.at[1], b.at[2] - a.at[2]) > kWarp + kFastest * float(dt);
    }
    [[nodiscard]] std::optional<Place> place(double t) const {
        if (places.empty()) return {};
        const auto next = t > places.rbegin()->first ? places.end() : places.lower_bound(uint32_t(std::max(0., std::ceil(t))));
        if (next == places.end()) {
            // Bridge at most two missing messages. Require two agreeing
            // velocities; do not predict a respawn, a kick or a turn.
            const auto last = std::prev(next);
            Place p = last->second;
            if (places.size() < 3 || !p.ap || p.standby != 255) return p;
            const auto mid = std::prev(last), first = std::prev(mid);
            const auto& a = first->second;
            const auto& b = mid->second;
            const float dt = float(last->first - mid->first), prior = float(mid->first - first->first);
            if (dt > 150 || prior > 150 || !a.ap || !b.ap || a.mission != p.mission || b.mission != p.mission ||
                a.standby != 255 || b.standby != 255) return p;
            float speed2 = 0, delta2 = 0;
            for (size_t i = 0; i < 3; ++i) {
                const float v = (p.at[i] - b.at[i]) / dt, diff = v - (b.at[i] - a.at[i]) / prior;
                speed2 += v*v;
                delta2 += diff*diff;
            }
            if (speed2 > kFastest*kFastest || delta2 > .16f*speed2 || speed2 < .000025f) return p;
            const float ratio = float(std::min(80., t - last->first)) / dt;
            for (size_t i = 0; i < 3; ++i) p.at[i] += (p.at[i] - b.at[i]) * ratio;
            return p.sane() ? p : last->second;
        }
        if (next == places.begin()) return next->second;
        const auto& [t0, a] = *std::prev(next);
        const auto& [t1, b] = *next;
        // Further than anything flies: the game or the friend's PC has put it there. Not through what is in between.
        if (jump(a, b, t1 - t0)) return t < t1 ? a : b;
        const float k = std::clamp(float((t - t0) / double(t1 - t0)), 0.f, 1.f);
        Place p = a;
        for (size_t i = 0; i < 3; ++i) p.at[i] += (b.at[i] - a.at[i]) * k;
        p.yaw += std::remainder(b.yaw - a.yaw, 6.2831853f) * k;
        p.arms = a.arms.towards(b.arms, k);
        p.aim = a.aim.towards(b.aim, k);
        return p;
    }
};
}  // namespace ac6::cooppartner
