#pragma once
// A guest without its host goes back to the garage (the user's decision, 2026-12-23; docs/coop_game_link.md chapter 5).
//
//   Watch      what a guest knows of the host, once a frame: wait, tell the pilot, and then the way home. A host who is
//              heard again in time changes nothing. Once the end of the mission is decided it takes its normal course,
//              and what was won is kept. The host itself, and those who lose a guest, play on.
//   Way        the way home is the game's own, the one of "give up" in its pause menu: 0x140D56F40. Nothing of the
//              mission is kept then, no clear, no reward and no rank, as when the pilot does it.
//
// Nothing of the game's code is changed. Watch on the presenting thread, Way::go on the game's.
#include "coop_sortie_native.hpp"
#include "mission_progress.hpp"
#include <algorithm>
#include <atomic>
#include <optional>
#include <string>

namespace ac6::coophome {
inline constexpr uint64_t kWait = 15000;                       // ms from the host's last word to the way home. This one number

// What the lobby and the news say of the host.
struct Host {
    bool lobby{};                                              // it is in the lobby this pilot went out with
    uint64_t quiet{};                                          // ms since its last word
    bool reached{};                                            // Steam still has it on the line: its PC is there, and busy
    bool here{};                                               // it is in this mission, by its last news, or loads it again
    bool won{};                                                // it has won it, or somebody has: the mission ends here too
    bool way{true};                                            // the game's own way home can be called here
    bool fell{};                                               // all were down, and the host has chosen: where it is, there this PC goes, at once
    bool stays{};                                              // this pilot has no garage yet (Room::homeless): he plays on alone
};
// Is who tells of the mission `host` still on the sortie on which this PC is in `mine`? One sortie can have two missions
// (4030, then 4200), and one PC is in the second while the other still ends the first.
[[nodiscard]] constexpr bool along(int32_t host, int32_t mine) noexcept {
    return host == mine || (host > 0 && host != progress::garage && host != coopsortie::kAcTest);
}
class Watch {
public:
    static constexpr uint64_t kTell = 5000;                    // ms of silence until the pilot is told; and told so long before the way home
    static constexpr uint64_t kSoon = 3000;                    // ms: "back to the garage" stands so long before it
    static constexpr uint64_t kBusy = 45000;                   // ms of silence on a line that stands: the host's game loads, or hangs
    static constexpr uint64_t kGone = 1000;                    // ms: the host's news may cross with the own ones
    static constexpr uint64_t kFirst = 60000;                  // ms the host's PC may need longer to load
    static constexpr uint64_t kBack = 2500;                    // ms: "the host is back"
    static constexpr uint64_t kAgain = 10000;                  // ms: the way home did not begin
    static constexpr int kTries = 3;
    static constexpr uint64_t kHitch = 500;                    // ms this PC stood still, and as long to read what came in meanwhile
    static constexpr uint64_t kEnds = 70000;                   // ms from a friend's win to the own end, after which a film may take as long as it likes: MissionNews::kOwnWay, MissionFinish::kPatience, and some more
    enum class Phase : uint8_t { none, lost, left, back };     // lost: no word of it. left: it is somewhere else
    struct View {
        Phase phase{};
        int seconds{};                                         // lost: until the way home
        bool soon{};                                           // "back to the garage", not "waiting"
        bool busy{};                                           // lost, but its PC is still on the line
        uint32_t number{};                                     // another one for every time the pilot is told
        bool hand{};                                           // it did not work: the pilot has to do it, by the pause menu
        bool stays{};                                          // nobody goes home: the mission goes on here
        bool operator==(const View&) const = default;
    };
    // `guest`: on a sortie of the lobby, and not as its host.
    void step(const progress::State& s, bool guest, const Host& h, uint64_t ms) {
        if (seen && ms - seen >= kHitch) hitch = ms;
        seen = ms;
        if (s.loaded && s.mission == progress::garage) { *this = Watch(v.number); return; }
        if (s.mission != mission || !guest) { const auto n = v.number; const auto w = s.mission == mission ? won : 0; *this = Watch(n); mission = s.mission; won = w; }
        // Seen there, also from the own way in: a host who gives up before this world stands is gone, he does not load slowly.
        met |= guest && s.mission > 0 && h.lobby && h.here && h.quiet < kTell;
        // On the way into a world nobody can go home, and nobody is told. The silence goes on counting: it is the lobby's.
        const bool flies = guest && s.loaded && s.running && s.mission > 0;
        const bool open = flies && s.outcome == progress::Outcome::open && !h.won;
        // A friend has won it, and in a moment it ends here as won; or it has just done so. Who lies there until the game
        // takes the world away has not lost it, whoever leaves. Never for a pilot without a lobby.
        const bool done = s.outcome == progress::Outcome::succeeded && (h.won || h.lobby || won);
        const bool ends = s.loaded && s.running && s.mission > 0 && (done || (h.won && s.outcome == progress::Outcome::open));
        won = ends ? won ? won : ms : 0;
        if (!open) { if (!asked) { v = {{}, 0, false, false, v.number}; gone = away = soon = 0; } holding = ends && (done || ms - won < kEnds); go = false; return; }
        if (asked) { hang(ms); return; }                       // under way: nothing calls it back
        // After a hitch of this PC the host's words of that time are still to be read.
        const uint64_t quiet = v.phase == Phase::none && hitch && ms - hitch < kHitch ? 0 : h.quiet;
        const bool heard = h.lobby && quiet < kTell;
        met |= heard && h.here;
        const auto since = [&](uint64_t& from, bool on) { from = on ? from ? from : ms : 0; return from ? ms - from : 0; };
        const uint64_t alone = since(gone, !h.lobby), elsewhere = since(away, heard && !h.here);
        // How long until the way home. Who has left the lobby cannot come back into it: only long enough to read it.
        std::optional<uint64_t> left;
        Phase p{};
        const auto until = [&](uint64_t is, uint64_t most) { left = most - std::min(is, most); };
        if (!h.lobby) { p = Phase::lost; until(alone, kTell); }
        else if (!heard) { p = Phase::lost; until(quiet, h.reached ? kBusy : kWait); }
        else if (const auto first = met ? kGone : kFirst; elsewhere >= first) { p = Phase::left; until(elsewhere, h.fell ? first : first + kTell); }
        // From the first second without a word on: who is shot down now has not lost the mission.
        holding = left || quiet >= kGone;
        if (!left) {
            if (v.phase == Phase::lost) { v = {Phase::back, 0, false, false, v.number}; back = ms; }
            else if (v.phase == Phase::left || (v.phase == Phase::back && ms - back >= kBack)) v = {{}, 0, false, false, v.number};
            soon = refused = 0;
            quit = false;
            return;
        }
        if (h.stays) {                                         // no way home: told for as long as it would take, and then no more
            quit |= !*left;
            if (quit) { v = {{}, 0, false, false, v.number}; holding = false; return; }
            if (v.phase != p) ++v.number;
            v = {p, int((*left + 999) / 1000), p == Phase::left || !h.lobby || *left <= kSoon, h.lobby && h.reached, v.number, false, true};
            return;
        }
        if (v.phase != p) ++v.number;
        v = {p, int((*left + 999) / 1000), p == Phase::left || !h.lobby || *left <= kSoon, h.lobby && h.reached, v.number};
        const uint64_t told = since(soon, v.soon);             // the line may break only after a long silence on it
        v.hand = v.soon && (!h.way || tries >= kTries || refused >= kAgain);
        go = !v.hand && !*left && (told >= kSoon || (h.fell && p == Phase::left));
        if (v.hand) holding = false;                           // who is down then has lost it, and that way leads home as well
    }
    // The way home is due, and has not been asked for. Not again before kAgain, and not for ever.
    [[nodiscard]] bool due() const noexcept { return go; }
    // `called`: the game was asked. False: something stood in the way, so in the next frame again.
    void went(bool called, uint64_t ms) noexcept {
        refused = called ? 0 : refused + std::min<uint64_t>(ms - std::min(at, ms), 100);   // a film in between does not count
        asked = called; at = ms; go = false;
        if (called) ++tries;
    }
    // Nothing that happens to the own AC ends the mission now.
    [[nodiscard]] bool holds() const noexcept { return holding || asked; }
    [[nodiscard]] const View& view() const noexcept { return v; }
    // This pilot goes, or has gone, home without the host: out of the lobby then, unless the host is still in it.
    [[nodiscard]] bool parts() const noexcept { return asked && v.phase == Phase::lost; }
    Watch() = default;
private:
    explicit Watch(uint32_t number) noexcept { v.number = number; }
    // The world still stands long after that: once more, if the host is not back.
    void hang(uint64_t ms) noexcept { if (ms - at >= kAgain) asked = false; }
    int32_t mission{};
    bool met{}, holding{}, go{}, asked{};
    bool quit{};                                               // stays: he has been told that the host is gone
    int tries{};
    uint64_t gone{}, away{}, back{}, soon{}, at{}, seen{}, hitch{}, won{};
    uint64_t refused{};                                        // ms in which the game was to be asked, and something stood in the way
    View v;
};
[[nodiscard]] inline std::wstring text(const Watch::View& v, bool ja) {
    using P = Watch::Phase;
    switch (v.phase) {
    case P::none: break;
    case P::back: return ja ? L"ホストとの接続が戻りました。" : L"Connection to the host restored.";
    case P::left:
        if (v.stays) return ja ? L"ホストがミッションを離れました。このまま続けられます。" : L"The host has left the mission. You can play on.";
        if (v.hand) return ja ? L"ホストがミッションを離れました。ポーズメニューから戻ってください。" : L"The host has left the mission. Leave from the pause menu.";
        return ja ? L"ホストがミッションを離れました。ガレージに戻ります。" : L"The host has left the mission. Returning to the garage.";
    case P::lost:
        if (v.hand) return ja ? L"ホストとの接続が切れました。ポーズメニューから戻ってください。" : L"Lost connection to the host. Leave from the pause menu.";
        if (v.soon && v.stays) return ja ? L"ホストの回線が切れたため解散。このまま続けられます。" : L"Lost the host's connection. Squad disbanded. You can play on.";
        if (v.soon) return ja ? L"ホストの回線が切れたため解散。ガレージに戻ります。" : L"Lost the host's connection. Squad disbanded, returning to the garage.";
        if (v.busy) return ja ? L"ホストの応答を待っています。" : L"Waiting for the host's PC.";
        return ja ? L"ホストとの接続が切れました。再接続待ち " + std::to_wstring(v.seconds) + L" 秒" : L"Lost connection to the host. Reconnecting: " + std::to_wstring(v.seconds) + L" s";
    }
    return {};
}

struct Way {
    static constexpr uint32_t kGiveUp = 0xD56F40;              // void(): what the pause menu's "give up" runs after "yes"
    static constexpr uint32_t kHome = 0xB059A0;                // bool(bool): asks for the garage; the last thing of the one above
    static constexpr uint32_t kScreen = 0x4E29CC0;             // the first thing it writes to; it makes one when there is none
    static constexpr uint32_t kGameData = 0x4E03A08, kBase = 0x88;   // int32: where home is
    using Call = void (*)();
    [[nodiscard]] static Call game(const mem::Memory& m) noexcept {
        constexpr mem::Signature code[]{
            // sub rsp,28 ; mov rax,[rip+screen] ; test rax,rax ; jne
            {kGiveUp, 12, {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x75, 0x2D, 0x0D, 0x04, 0x48}},
            // mov byte [rax+3FAE],1 ; call ; xor ecx,ecx ; add rsp,28 ; jmp kHome
            {kGiveUp + 0x3E, 12, {0xC6, 0x80, 0xAE, 0x3F, 0x00, 0x00, 0x01, 0xE8, 0x96, 0xE5, 0x9B, 0x00}},
            {kGiveUp + 0x4A, 11, {0x33, 0xC9, 0x48, 0x83, 0xC4, 0x28, 0xE9, 0x0B, 0xEA, 0xDA, 0xFF}},
            // movzx edi,cl ; mov rax,[rip+game data] ; mov ebx,[rax+88]
            {kHome + 0x11, 10, {0x0F, 0xB6, 0xF9, 0x48, 0x8B, 0x05, 0x4D, 0xE0, 0x2F, 0x04}},
            {kHome + 0x1B, 6, {0x8B, 0x98, 0x88, 0x00, 0x00, 0x00}},
        };
        if (!mem::supported(m)) return nullptr;
        for (const auto& c : code) if (!mem::matches(m, c)) return nullptr;
        return reinterpret_cast<Call>(m.base() + kGiveUp);
    }
    // What stands in its way? Nothing: no other world is asked for, home is the garage, and the end is not decided yet.
    enum class Bar : uint8_t { none, unreadable, asked, mission, base, flags, decided };
    [[nodiscard]] static const char* name(Bar b) noexcept {
        static constexpr const char* names[]{"nothing", "not readable", "another world is asked for", "another mission", "home is not the garage", "no flags", "the end is decided"};
        return names[size_t(b)];
    }
    [[nodiscard]] static Bar bar(const mem::Memory& m, int32_t mission, int script) noexcept {
        const auto game = mem::ptr(m, m.base() + coopsortie::rva::GameMan), data = mem::ptr(m, m.base() + kGameData);
        int32_t asked{}, is{}, home{};
        if (!game || !data || !mem::ptr(m, m.base() + kScreen) || !mem::get(m, game + coopsortie::off::Game_Request, asked) ||
            !mem::get(m, game + coopsortie::off::Game_Mission, is) || !mem::get(m, data + kBase, home)) return Bar::unreadable;
        if (asked != -1) return Bar::asked;
        if (is != mission || mission == progress::garage) return Bar::mission;
        if (home != progress::garage) return Bar::base;
        const auto flags = progress::Flags::open(m);
        if (!flags) return Bar::flags;
        namespace c = progress::common;
        for (const int n : {c::won, c::wonShown, c::lost, c::lostShown, c::lostShownToo, c::over})
            if (const auto on = flags->get(m, progress::flagOf(script, n)); !on) return Bar::flags; else if (*on) return Bar::decided;
        return Bar::none;
    }
    // Has the game taken it?
    [[nodiscard]] static bool asked(const mem::Memory& m) noexcept {
        const auto game = mem::ptr(m, m.base() + coopsortie::rva::GameMan);
        int32_t to{};
        return game && mem::get(m, game + coopsortie::off::Game_Request, to) && to == progress::garage;
    }
};
// The one call, handed from the presenting thread to the game's.
class Errand {
public:
    enum class Reply : uint8_t { none, taken, unheard, refused };   // unheard: called, and nothing came of it. refused: not called
    // The presenting thread, in every frame while it is due. `script`: State::script.
    void want(int32_t mission, int script) noexcept { job.store(uint64_t(uint32_t(mission)) << 32 | uint32_t(script), std::memory_order_release); }
    void drop() noexcept { job.store(0, std::memory_order_release); }
    [[nodiscard]] Reply reply() noexcept { return Reply(said.exchange(0, std::memory_order_acq_rel)); }
    // In the update of the own AC. `may`: the world runs, and neither a film nor a menu stands.
    template <class F> void work(const mem::Memory& m, bool may, F&& call) {
        if (!may || !job.load(std::memory_order_acquire)) return;
        const auto j = job.exchange(0, std::memory_order_acq_rel);
        if (!j) return;
        const auto bar = Way::bar(m, int32_t(j >> 32), int(uint32_t(j)));
        const bool ok = bar == Way::Bar::none;
        if (ok) call(); else barred.store(uint8_t(bar), std::memory_order_relaxed);
        // A yes stands until it is read: asked once more in the same moment the game says no, it is on its way.
        uint8_t none{};
        if (ok) said.store(uint8_t(Way::asked(m) ? Reply::taken : Reply::unheard), std::memory_order_release);
        else (void)said.compare_exchange_strong(none, uint8_t(Reply::refused), std::memory_order_acq_rel);
    }
    // Of the last refusal.
    [[nodiscard]] Way::Bar why() const noexcept { return Way::Bar(barred.load(std::memory_order_relaxed)); }
private:
    std::atomic<uint64_t> job{};
    std::atomic<uint8_t> said{}, barred{};
};
}  // namespace ac6::coophome
