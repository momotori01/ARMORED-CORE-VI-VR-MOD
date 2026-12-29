#pragma once
// The crack of a cockpit spark (docs/cockpit_sparks.md). As in boot_sound.hpp the game plays one of its own sounds itself:
// nothing of it is copied or shipped, volume settings and output device are the game's. Here the sound also has a place: it
// comes from the gap the sparks fly out of.
//
// AC6VR_SPARK_SOUND: 0 = silent, 1.. = kSounds, the numbers of the film that the user hears them in.
#include "boot_sound.hpp"
#include "cockpit_sparks.hpp"
#include "own_sounds.hpp"
#include <algorithm>
#include <cmath>

namespace ac6::spark {
// `cutMs`: the game's sound rings on for seconds, or until it is stopped: from its start on it fades, and is gone after so long. The
// engine is told at once, so it ends whether pictures come or not. 0 = to its end.
// `away`: metres to the place it is set down at, in the direction of the gap. The game spreads a sound that is close over both
// ears: too near, and left cannot be told from right. What the way takes off is in the gain.
struct Sound { uint32_t event; const char* name; float gain; int cutMs; float away; };
inline constexpr std::array<Sound, 6> kSounds{{
    {boot::number("play_s000610300"), "s000610300", 6.f, 0, 50},        // a burnt wreck
    {boot::number("play_s008800010"), "s008800010", 14.f, 1700, 2},   // a torn cable: goes on until it is stopped
    {boot::number("play_s000871012"), "s000871012", 1.2f, 0, 60},       // arcs and sparks of a mission
    {boot::number("play_s000800075"), "s000800075", 4.f, 0, 50},        // the cables of the garage: one at a time, a new one is dropped
    {boot::number("play_s000650111"), "s000650111", 10.f, 0, 10},       // current on a machine
    {boot::number("play_s005000400"), "s005000400", 1.3f, 1700, 10},  // a machine that cannot move: goes on until it is stopped
}};
inline constexpr int kFirst = 2;  // the user's choice (12-23)
// Of the second the five recordings are played one at a time from the table of our own: one for a spark, to its end, without the
// echo and the other pitch that the game gives it. Then a rest: single cracks, not a hiss. Sparks that fly meanwhile have no sound
// of their own; a recording has several cracks.
inline constexpr float kNear = 10;            // metres; there is no curve for the distance in the table
inline constexpr int64_t kRestMs = 350;
// The eight switches fall within an eighth of a second (Ignition::trip): one clunk, from between the two decks.
inline constexpr Sound kFall{boot::number("play_c000007064"), "c000007064", 4.f, 0, 10};
[[nodiscard]] inline int chosen() {
    static const int value = [] {
        wchar_t v[3]{};
        const auto n = GetEnvironmentVariableW(L"AC6VR_SPARK_SOUND", v, 3);
        return n == 1 && v[0] >= L'0' && v[0] <= L'0' + int(kSounds.size()) ? int(v[0] - L'0') : kFirst;
    }();
    return value;
}

// A switch or button that a finger has worked: which of the recordings of ownsound::Click, or 0 = silent. AC6VR_CLICK_SOUND.
inline constexpr int kClickFirst = 1;
[[nodiscard]] inline int clickChosen() {
    static const int value = [] {
        wchar_t v[3]{};
        const auto n = GetEnvironmentVariableW(L"AC6VR_CLICK_SOUND", v, 3);
        return n == 1 && v[0] >= L'0' && v[0] <= L'1' + (ownsound::ClickLast - ownsound::Click) ? int(v[0] - L'0') : kClickFirst;
    }();
    return value;
}

struct Vec { float x, y, z; };
// Wwise 2021.1: where an object is and how it is turned. x right, y up, z ahead, as in the seat.
struct Place { Vec ahead, up, at; };
static_assert(sizeof(Place) == 36);
struct Engine : boot::Engine {
    int (*setPlace)(uint64_t object, const Place&){};
    int (*ears)(uint64_t listener, Place&){};
    [[nodiscard]] bool usable() const { return boot::Engine::usable() && setPlace && ears; }
    [[nodiscard]] static Engine of(HMODULE exe) {
        Engine e;
        static_cast<boot::Engine&>(e) = boot::Engine::of(exe);
        const auto find = [&](auto& f, const char* name) {
            f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(reinterpret_cast<void*>(GetProcAddress(exe, name)));
        };
        find(e.setPlace, "?SetPosition@SoundEngine@AK@@YA?AW4AKRESULT@@_KAEBVAkTransform@@@Z");
        find(e.ears, "?GetPosition@Query@SoundEngine@AK@@YA?AW4AKRESULT@@_KAEAVAkTransform@@@Z");
        return e;
    }
};
// The head in the seat: the rows of the view, and the eye.
struct Head { Vec right, up, ahead, at; };

class Player {
    static constexpr uint64_t kObject = 0xAC6'0000'5A00ull;  // one for each gap: a new crack does not move the last one
    static constexpr int64_t kMs = 1'000'000;
    static constexpr int64_t kLongest = 4'000 * kMs;  // none of them sounds for longer
    struct Gap { Vec from{}; float away{}; int64_t since{}; uint32_t event{}, playing{}; };  // what sounded there last
    std::mutex guard;
    Engine engine;
    soundgate::Gate gate;
    // Friend impacts also work outside the cabin. They run on the presentation
    // clock, independent of the clocks of the cockpit and its spark effects.
    soundgate::Gate kickGate;
    bool kickKnown{};
    uint32_t kickPlaying{};
    std::array<Gap, CockpitSparkMounts::sites.size() + 3> gaps{};  // and one for the switches that fall, one for each hand that works one
    bool known{};
    int64_t rests{};     // until then no other of the second
    int take{};
    uint32_t dice{0x5a5a1u};
    static bool sound(const Vec& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
    static float dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
public:
    struct Said {
        enum What { Silent, NoEngine, NoPlace, Refused, Started, Ended, Resting } what{};
        uint32_t event{}, playing{};
        float gain{};
        Vec way{};    // from the head to the gap: right, up, ahead
        Place ears{}; // the listener in the world of the game
        int64_t ms{}; // how long it sounded: a sound that the game has dropped ends at once
        bool lost{};  // the engine did not know the number of our own table
    };
private:
    // The listener in the world of the game. An object is known to the engine only when it has worked through its orders.
    bool listen(uint64_t object, Place& e) {
        uint64_t listener[4]{};
        uint32_t count = 4;
        if (engine.defaultListeners && engine.defaultListeners(object) != 1) return false;
        return engine.listeners(object, listener, count) == 1 && count && engine.ears(listener[0], e) == 1 && sound(e.ahead) && sound(e.up) &&
               sound(e.at) && std::abs(dot(e.ahead, e.ahead) - 1) <= .1f && std::abs(dot(e.up, e.up) - 1) <= .1f;
    }
    // Set down where the gap is, as seen from the head now, `away` metres from the listener. How near it really is, 0 = it cannot be said.
    float put(uint64_t object, const Vec& gapAt, float away, const Head& head, const Place& e, Vec& way) {
        const Vec d{gapAt.x - head.at.x, gapAt.y - head.at.y, gapAt.z - head.at.z};
        const float reach = std::sqrt(dot(d, d));
        if (!(reach > .05f && reach < 5.f)) return 0;
        way = {dot(d, head.right) / reach, dot(d, head.up) / reach, dot(d, head.ahead) / reach};
        const Vec right{e.up.y * e.ahead.z - e.up.z * e.ahead.y, e.up.z * e.ahead.x - e.up.x * e.ahead.z, e.up.x * e.ahead.y - e.up.y * e.ahead.x};
        const auto world = [&](float r, float u, float a, float o) { return o + away * (way.x * r + way.y * u + way.z * a); };
        const Place at{e.ahead, e.up, {world(right.x, e.up.x, e.ahead.x, e.at.x), world(right.y, e.up.y, e.ahead.y, e.at.y),
                                       world(right.z, e.up.z, e.ahead.z, e.at.z)}};
        return engine.setPlace(object, at) == 1 ? reach : 0;
    }
public:
    explicit Player(const Engine& e) : engine(e) {}
    // Once per crack, never per eye.
    // `own`: the table of our own is loaded.
    Said crack(const CockpitSparks::Cue& cue, const Head& head, int choice, bool own = false) {
        const std::lock_guard lock(guard);
        Said out;
        if (choice <= 0 || choice > int(kSounds.size())) return out;
        out.what = Said::NoEngine;
        if (!engine.usable() || !engine.initialized()) return out;
        Sound sound_ = kSounds[size_t(choice - 1)];
        if (choice == kFirst) {
            if (cue.nowNs < rests && rests - cue.nowNs < kLongest) { out.what = Said::Resting; return out; }
            if (own) {
                dice ^= dice << 13; dice ^= dice >> 17; dice ^= dice << 5;
                constexpr int takes = ownsound::SparkLast - ownsound::Spark + 1;
                take = (take + 1 + int(dice % (takes - 1))) % takes;  // never the same twice
                sound_ = {ownsound::id('e', ownsound::Spark + take), "", 1, 0, kNear};
            }
        }
        size_t gap = 0;
        const auto& sites = CockpitSparkMounts::sites;
        for (size_t i = 0; i < sites.size(); ++i)
            if (sites[i].pos.x == cue.mount.pos.x && sites[i].pos.y == cue.mount.pos.y && sites[i].pos.z == cue.mount.pos.z) gap = i;
        const uint64_t object = kObject + gap;
        out.what = Said::NoPlace;
        // It is heard through the game's default listener. Without its place the sound would come from the middle of the map.
        if (!known || !listen(object, out.ears)) {
            known = false;  // the game may have let go of all objects: announced again with the next picture
            return out;
        }
        const Vec from{(cue.placed ? cue.from : cue.mount.pos).x, (cue.placed ? cue.from : cue.mount.pos).y, (cue.placed ? cue.from : cue.mount.pos).z};
        const float reach = put(object, from, sound_.away, head, out.ears, out.way);
        if (!(reach > 0)) return out;
        out.event = sound_.event;
        // Calm crackle lies well below a hit; the second and third of a volley are smaller, and no two are alike.
        using Mode = CockpitSparks::Mode;
        dice ^= dice << 13; dice ^= dice >> 17; dice ^= dice << 5;
        const float decibels = (cue.mode == Mode::Surge ? -2.f : cue.mode == Mode::Shutdown ? -3.f : -7.f) - (cue.again ? 3.f : 0.f) -
                               3.f + 4.5f * float(dice >> 8) / 16777216.f;
        const float g = std::min(boot::kMostGain, sound_.gain * std::pow(10.f, decibels / 20.f) * std::min(1.3f, .8f / std::max(.45f, reach)));
        const bool mine = own && choice == kFirst;
        const auto& recording = ownsound::kTakes[size_t(ownsound::Spark + take)];
        const auto t = gate.post(engine, {soundgate::Kind::Spark, mine, out.event, object, g, mine ? recording.ms : 0, sound_.cutMs, mine ? recording.decibels : 0}, uint64_t(cue.nowNs / kMs));
        out.gain = t.gain;
        out.playing = t.playing;
        out.what = out.playing ? Said::Started : t.held() ? Said::Resting : Said::Refused;
        out.lost = mine && t.what == soundgate::Told::Refused;
        if (choice == kFirst && out.playing) rests = cue.nowNs + ((own ? ownsound::kTakes[size_t(ownsound::Spark + take)].ms : sound_.cutMs) + kRestMs) * kMs;
        if (out.playing) gaps[gap] = {from, sound_.away, cue.nowNs, out.event, out.playing};
        return out;
    }
    // Where the rest of the cabin is not seen, neither are the sparks: what would go on until it is stopped is stopped.
    void hush() {
        const std::lock_guard lock(guard);
        for (auto& g : gaps) {
            if (g.playing) engine.stop(g.playing, 60, 4);
            gate.gone(g.playing);
            g.playing = 0;
        }
    }
    // The AC's heavy metal clunk, just ahead and below the listener. Keep it
    // close as the pilot boosts past. A separate emitter leaves the switches alone.
    Said kickFrame(uint64_t nowMs, bool active, bool hit, bool own) {
        const std::lock_guard lock(guard);
        constexpr uint64_t object = 0xAC6'0000'5B00ull;
        Said out;
        if (!active && !kickPlaying) { kickKnown = false; return out; }
        if (active && kickKnown && !hit && !kickPlaying) return out;
        if (!engine.usable() || !engine.initialized()) {
            kickKnown = false;
            kickPlaying = 0;
            if (hit) out.what = Said::NoEngine;
            return out;
        }
        if (kickPlaying) {
            kickGate.watch(engine, nowMs);
            if (!engine.eventOf(kickPlaying)) kickPlaying = 0;
        }
        if (!active) { kickKnown = false; return out; }
        if (!kickKnown) kickKnown = engine.registerObject(object, "AC6VR kick") == 1;
        if (!hit && !kickPlaying) return out;
        constexpr Head head{{1,0,0}, {0,1,0}, {0,0,1}, {}};
        if (!kickKnown || !listen(object, out.ears) ||
            !(put(object, {0,-.35f,1}, kNear, head, out.ears, out.way) > 0)) {
            kickKnown = false;
            if (hit) out.what = Said::NoPlace;
            return out;
        }
        if (!hit) return out;
        const auto& clunk = ownsound::kTakes[ownsound::Fall];
        out.event = own ? ownsound::id('e', ownsound::Fall) : kFall.event;
        auto t = kickGate.post(engine, {soundgate::Kind::Kick, own, out.event, object, own ? 1.f : kFall.gain,
                                        own ? clunk.ms : 0, 0, own ? clunk.decibels : 0}, nowMs);
        if (own && t.what == soundgate::Told::Refused) {
            out.event = kFall.event;
            t = kickGate.post(engine, {soundgate::Kind::Kick, false, out.event, object, kFall.gain}, nowMs);
        }
        out.playing = t.playing;
        if (t.playing) kickPlaying = t.playing;
        out.what = t.playing ? Said::Started : t.held() ? Said::Resting : Said::Refused;
        return out;
    }
    Said fall(int64_t now, const Head& head, bool own = false) {
        const std::lock_guard lock(guard);
        constexpr size_t gap = CockpitSparkMounts::sites.size();
        constexpr Vec from{0, .6f, .35f};
        const uint64_t object = kObject + gap;
        Said out;
        out.what = Said::NoEngine;
        if (!engine.usable() || !engine.initialized()) return out;
        out.what = Said::NoPlace;
        if (!known || !listen(object, out.ears)) {
            known = false;
            return out;
        }
        const float away = own ? kNear : kFall.away, loud = own ? 1.f : kFall.gain;
        if (!(put(object, from, away, head, out.ears, out.way) > 0)) return out;
        out.event = own ? ownsound::id('e', ownsound::Fall) : kFall.event;
        const auto& take_ = ownsound::kTakes[ownsound::Fall];
        const auto t = gate.post(engine, {soundgate::Kind::Fall, own, out.event, object, loud, own ? take_.ms : 0, 0, own ? take_.decibels : 0}, uint64_t(now / kMs));
        out.gain = t.gain;
        out.playing = t.playing;
        out.what = out.playing ? Said::Started : t.held() ? Said::Silent : Said::Refused;
        out.lost = own && t.what == soundgate::Told::Refused;
        if (out.playing) gaps[gap] = {from, away, now, out.event, out.playing};
        return out;
    }
    // Under a finger, `at` in the seat. Only from the table of our own: the game's numbers would bring an echo. One that is still
    // going gives way to the next one of the same hand, so nothing piles up.
    Said click(int64_t now, int hand, Vec at, const Head& head, int choice, float loud = 1, soundgate::Kind kind = soundgate::Kind::Switch) {
        const std::lock_guard lock(guard);
        Said out;
        if (choice <= 0 || choice > ownsound::ClickLast - ownsound::Click + 1 || hand < 0 || hand > 1) return out;
        out.what = Said::NoEngine;
        if (!engine.usable() || !engine.initialized()) return out;
        const size_t gap = CockpitSparkMounts::sites.size() + 1 + size_t(hand);
        const uint64_t object = kObject + gap;
        out.what = Said::NoPlace;
        if (!known || !listen(object, out.ears)) {
            known = false;
            return out;
        }
        if (!(put(object, at, kNear, head, out.ears, out.way) > 0)) return out;
        out.event = ownsound::id('e', ownsound::Click + choice - 1);
        if (gaps[gap].playing) {
            engine.stop(gaps[gap].playing, 10, 4);
            gate.gone(gaps[gap].playing);
            gaps[gap].playing = 0;
        }
        const auto& take_ = ownsound::kTakes[size_t(ownsound::Click + choice - 1)];
        const auto t = gate.post(engine, {kind, true, out.event, object, loud, take_.ms, 0, take_.decibels}, uint64_t(now / kMs));
        out.gain = t.gain;
        out.playing = t.playing;
        out.what = out.playing ? Said::Started : t.held() ? Said::Silent : Said::Refused;
        out.lost = t.what == soundgate::Told::Refused;
        if (out.playing) gaps[gap] = {at, kNear, now, out.event, out.playing};
        return out;
    }
    // Every frame, before the crack of this frame. What still sounds stays at its gap: the machine flies on and the head turns.
    // Tells of one that has ended. `shown`: the cabin is there to be heard.
    Said frame(int64_t now, bool shown, const Head& head) {
        const std::lock_guard lock(guard);
        Said out;
        if (shown && engine.usable() && engine.initialized()) {
            gate.watch(engine, uint64_t(now / kMs));
            if (!known) {
                known = true;
                for (size_t i = 0; i < gaps.size(); ++i) known = engine.registerObject(kObject + i, "AC6VR spark") == 1 && known;
            }
            Place e{};
            bool asked = false, there = false;
            for (size_t i = 0; i < gaps.size(); ++i) {
                auto& g = gaps[i];
                if (!g.playing) continue;
                if (!engine.eventOf(g.playing) || now < g.since || now - g.since > kLongest) {
                    if (out.what == Said::Silent) out = {Said::Ended, g.event, g.playing, 0, {}, {}, (now - g.since) / kMs};
                    g.playing = 0;
                    continue;
                }
                if (!asked) there = listen(kObject + i, e);
                asked = true;
                Vec way;
                if (there) put(kObject + i, g.from, g.away, head, e, way);
            }
        }
        return out;
    }
};
inline Player& player() {
    static Player one{Engine::of(GetModuleHandleW(nullptr))};
    return one;
}
}  // namespace ac6::spark
