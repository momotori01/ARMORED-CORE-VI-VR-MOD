#pragma once
// Numbers of this MOD's own for recordings that the game has loaded (docs/cockpit_sparks.md). The game's numbers bring more with
// them than the recording: another pitch, an echo of the place, one at a time, on and on until it is stopped. Here the game's sound
// engine (Wwise 2021.1) is given a small table of its own kind, a bank: which recording, through which volume settings, how loud.
// Nothing of the game is in it. It holds the numbers of its recordings, as many of the game's own banks do for those of others; the
// recordings themselves stay where the game has them. If the engine does not take it, the game's numbers are played (event() is 0).
#include "boot_sound.hpp"
#include <span>
#include <vector>

namespace ac6::ownsound {
struct Take {
    uint32_t recording, bytes;  // its number, and its size in the game's bank
    uint32_t bus;               // where the game's own sound of it goes: that decides which volume settings count
    float decibels;             // on top of the recording
    uint8_t priority;           // when the game has too many voices: 50 is ordinary
    bool placed;                // it comes from where its object is; else from nowhere
    int ms;
};
enum Name : int { Spark, SparkLast = 4, Alarm, Fall, Hide, Click, ClickLast = Click + 2, Count };
// By the levels in the game's files (12-23): sparks 5 dB over the hum of the training ground when the AC is hit hard, the clunk 12,
// the alarm 16, as loud as the COM speaks.
inline constexpr std::array<Take, Count> kTakes{{
    {915835332u, 20975, 1048449605u, 20.f, 60, true, 1156},   // s008800010, a torn cable: its five recordings
    {301000866u, 67338, 1048449605u, 20.f, 60, true, 2183},
    {634079373u, 42054, 1048449605u, 20.f, 60, true, 1868},
    {89412033u, 29115, 1048449605u, 20.f, 60, true, 1488},
    {822026404u, 29285, 1048449605u, 20.f, 60, true, 1581},
    {263416301u, 9476, 1026808410u, 2.5f, 90, false, 324},    // f000000018, an alarm of the combat display
    {930372075u, 6870, 2796377370u, 18.f, 80, true, 653},     // c000007064, a heavy clunk
    {34844929u, 15046, 2989657491u, 4.5f, 60, false, 491},    // f000002100, tones that step up: hide_sound.hpp. 6 dB below the
                                                              // alarm, by the bus of the menus: that one goes on in the pause
    {232190872u, 2090, 2796377370u, 21.5f, 70, true, 62},     // f000000000, a light dry click: a switch under the finger. 6 dB below the clunk
    {126028563u, 3024, 2796377370u, 13.f, 70, true, 158},     // two knocks 50 ms apart. This one and the next are only to compare
    {90269231u, 3298, 2796377370u, 8.5f, 70, true, 305},      // a low knock     (AC6VR_CLICK_SOUND=2, 3): cs_main uses them, others hold them
}};
[[nodiscard]] constexpr uint32_t id(char kind, int n) noexcept {
    char name[]{'a', 'c', '6', 'v', 'r', '_', 'o', 'w', 'n', '_', kind, '_', char('a' + n)};
    return boot::number({name, sizeof name});
}
inline constexpr uint32_t kBank = id('b', 0);

// The bank, version 135 as the game's own: a sound, an action that plays it and an event that calls the action, for each take.
class Bytes {
    std::vector<uint8_t> all;
public:
    template <class T> Bytes& put(T v) {
        const auto* p = reinterpret_cast<const uint8_t*>(&v);
        all.insert(all.end(), p, p + sizeof v);
        return *this;
    }
    Bytes& nothing(size_t n) { all.resize(all.size() + n); return *this; }
    Bytes& text(std::string_view s) { all.insert(all.end(), s.begin(), s.end()); return *this; }
    // Behind its length, as everything in there.
    Bytes& block(const Bytes& b) { put(uint32_t(b.all.size())); all.insert(all.end(), b.all.begin(), b.all.end()); return *this; }
    [[nodiscard]] std::vector<uint8_t> take() { return std::move(all); }
};
[[nodiscard]] inline std::vector<uint8_t> bank(std::span<const Take> takes) {
    Bytes things;
    things.put(uint32_t(takes.size() * 3));
    const auto thing = [&](uint8_t type, const Bytes& b) { things.put(type).block(b); };
    for (int n = 0; n < int(takes.size()); ++n) {
        const auto& t = takes[size_t(n)];
        Bytes s;
        s.put(id('s', n)).put(0x00040001u).put(uint8_t(0)).put(t.recording).put(t.bytes).put(uint8_t(0));  // Vorbis, in memory
        s.nothing(3).put(t.bus).put(0u).put(uint8_t(1));             // no effects; the bus; no parent; a priority of its own
        s.put(uint8_t(2)).put(uint8_t(6)).put(uint8_t(7)).put(t.decibels).put(float(t.priority)).put(uint8_t(0));
        if (t.placed) s.put(uint8_t(3)).put(uint8_t(1));             // a place of its own; without a curve for the distance
        else s.put(uint8_t(1));                                      // the two channels as they are
        s.nothing(1 + 4);                                            // no echo
        s.put(uint8_t(0)).put(uint8_t(1)).nothing(2 + 1 + 1);        // no limit
        s.nothing(2 + 2);                                            // no states, no curves
        thing(2, s);
        Bytes a;
        a.put(id('a', n)).put(uint16_t(0x0403)).put(id('s', n)).nothing(3).put(uint8_t(4)).put(kBank);
        thing(3, a);
        Bytes e;
        e.put(id('e', n)).put(uint8_t(1)).put(id('a', n));
        thing(4, e);
    }
    Bytes head;
    head.put(135u).put(kBank).put(boot::number("sfx")).put(16u).put(0xCC7u);
    Bytes out;
    out.text("BKHD").block(head).text("HIRC").block(things);
    return out.take();
}

// Given to the engine once; it reads the table on a thread of its own.
class Table {
public:
    using Done = void (*)(unsigned long bank, const void* data, int result, void* cookie);
    using Load = int (*)(const void* data, unsigned long size, Done, void* cookie, unsigned long& bank);
    enum State : int { New, Asked, Ready, Refused };
private:
    static constexpr int kGood = 1, kThere = 69;  // AKRESULT: done, already loaded
    Load load{};
    bool (*initialized)(){};
    const std::vector<uint8_t> data = bank(kTakes);
    std::atomic<int> state{New}, result{};
    int failed{};
    bool given{};  // up: the game's numbers for the rest of the run
    static void done(unsigned long, const void*, int r, void* self) {
        auto& t = *static_cast<Table*>(self);
        t.result = r;
        t.state = r == kGood || r == kThere ? Ready : Refused;
    }
public:
    Table(Load l, bool (*i)()) : load(l), initialized(i) {}
    // Every frame of the render thread. True once, when it has become clear.
    bool frame() {
        const int was = told;
        if (state == New && initialized && initialized()) {
            if (!load) state = Refused;
            else {
                state = Asked;
                unsigned long got = 0;
                const int r = load(data.data(), static_cast<unsigned long>(data.size()), &done, this, got);
                if (r != kGood) done(got, nullptr, r, this);
            }
        }
        told = state;
        return told != was && told >= Ready;
    }
    [[nodiscard]] bool ready() const { return state == Ready; }
    // For the log: why the game's numbers are played instead.
    [[nodiscard]] std::string why() const {
        if (state == Ready) return "loaded";
        if (!load) return "the game has no function to take it";
        if (given) return "given up, three of its sounds in a row were not known or ended at once (are their recordings in memory?)";
        const int r = result;
        return "refused by the sound engine, AKRESULT=" + std::to_string(r) + (r == 2 ? " (failed)" : r == 7 ? " (wrong version of the bank)" : r == 8 ? " (it could not be read)" : r == 52 ? " (no memory)" : "");
    }
    // The number of a take, 0 = to be played by the game's.
    [[nodiscard]] uint32_t event(int name) const { return ready() ? id('e', name) : 0; }
    // The engine did not know a number of the table: the game has let go of its banks. Asked for again.
    void lost() { if (state == Ready) state = miss() ? Refused : New; }
    // A sound has ended by itself. One whose recording is not in memory is taken, too, but it ends at once.
    void ended(uint32_t event_, int64_t ms) {
        for (int n = 0; n < Count; ++n) {
            if (event_ != id('e', n) || state != Ready) continue;
            if (ms * 2 >= kTakes[size_t(n)].ms) failed = 0;
            else if (miss()) state = Refused;
        }
    }
private:
    bool miss() { return given = ++failed >= 3; }
    int told{New};
};
inline Table& table() {
    static Table one{reinterpret_cast<Table::Load>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(nullptr),
                         "?LoadBankMemoryCopy@SoundEngine@AK@@YA?AW4AKRESULT@@PEBXKP6AXK0W43@PEAX@Z2AEAK@Z"))),
                     boot::Engine::of(GetModuleHandleW(nullptr)).initialized};
    return one;
}
}  // namespace ac6::ownsound
