#pragma once
// A squad begins a mission together (BACKLOG 203). Who is out of the film at its start first waits in the dark cabin; when the last one
// is out of his, everybody may start at the same moment. Nobody waits longer than kLongest after his own film. The same after "again"
// and "from the checkpoint". Films in the middle of a mission make nobody wait: how far apart they ended is only written down.
// docs/coop_game_link.md chapter 5.
//
// "Out of the film" is what the mission's script says itself (mission_progress.hpp, running): it comes 0.1 s after the controls, in every
// mission. Friends tell that in the mission's news (0x54) anyway, also those with an older version. The packet of this file adds what
// those do not know: "I am not waiting any more", so that one who has waited long enough takes the others with him, and the films.
//
// Not waited for: who has left the lobby, is in the garage, has the mission behind him, or has not been heard for kSilent.
//
// After a restart the news of a friend may still be those of the world before. So each friend's world is told apart by the number of
// its load: the one that counted for the own last try does not count for this one.
//
// Knows neither the game nor Steam, and starts nothing. step(), waits(), packet(), said(): one thread. hear() may come from another one.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace ac6::coopwait {
inline constexpr uint8_t kStart = 0x5E, kVersion = 1;          // the first two bytes
inline constexpr int32_t kGarage = 9001;

// How things are here, every frame.
struct Here {
    int32_t mission{-1};
    uint32_t load{};                                           // another number for every world
    bool world{};                                              // false while the next one loads
    bool running{};                                            // the mission's body runs: the film at its start is over
    bool controls{};                                           // no load, no film
    bool film{};
    int start{};                                               // progress::Start, once it is running
};
// What a friend's news said last (coopnews::Facts).
struct Told {
    int32_t mission{};
    uint32_t load{};
    bool running{};
    bool past{};                                               // won there, or given up
};
struct Word {
    enum class What : uint8_t { begun, there, garage, past, silent, left, all, with, longest, nobody, film };
    What what{};
    uint64_t pilot{};                                          // there .. left, with, film
    std::vector<uint64_t> of;                                  // begun, longest, with: who is missing. all: who was waited for
    uint64_t after{};                                          // ms since the own film was over
    int64_t apart{};                                           // film: the friend's ended so many ms after the own one
    int32_t mission{};
    int start{};
    uint64_t load{}, way{}, seen{};                            // begun: ms of the load, from there to the film, and of the film
};
// `tag`: the four digits the log has for a pilot. No names, no numbers of Steam.
template<class Tag> [[nodiscard]] std::string line(const Word& w, Tag&& tag) {
    const auto who = [&](uint64_t id) { char b[8]{}; std::snprintf(b, sizeof b, "%04X", unsigned(tag(id)) & 0xFFFFu); return std::string(b); };
    std::string of;
    for (const auto id : w.of) of += (of.empty() ? "" : ",") + who(id);
    if (of.empty()) of = "none";
    const auto ms = std::to_string(w.after);
    using enum Word::What;
    switch (w.what) {
    case begun: return "begun mission=" + std::to_string(w.mission) + " start=" + std::to_string(w.start) + " load=" + std::to_string(w.load) +
                       " to the film=" + std::to_string(w.way) + " film=" + std::to_string(w.seen) + " waits for=" + of;
    case there: return who(w.pilot) + " is there after=" + ms;
    case garage: return who(w.pilot) + " is in the garage after=" + ms;
    case past: return who(w.pilot) + " has it behind him after=" + ms;
    case silent: return who(w.pilot) + " is not heard any more after=" + ms;
    case left: return who(w.pilot) + " has left after=" + ms;
    case all: return "over after=" + ms + " all there, waited for=" + of;
    case with: return "over after=" + ms + " with " + who(w.pilot) + ", who does not wait any more, without=" + of;
    case longest: return "over after=" + ms + " the longest, without=" + of;
    case nobody: return "over after=" + ms + " nobody else is on this sortie";
    default: return "film over here, " + who(w.pilot) + " by=" + std::to_string(w.apart) + " mission=" + std::to_string(w.mission);
    }
}

class StartWait {
public:
    static constexpr uint64_t kLongest = 30000;                // ms after the own film. The user's number
    static constexpr uint64_t kSilent = 10000;                 // ms without a packet. A PC that loads is still heard (at most 2.4 s without, 12-26)
    static constexpr uint64_t kEvery = 500, kSoon = 60;        // ms between two packets; right after a change
    static constexpr uint64_t kAfterFilm = 3000, kNoFilm = 60000;   // ms of controls that count as begun should the script never say so
    static constexpr uint64_t kApart = 60000;                  // films that ended further apart are not the same one
    static constexpr size_t kSize = 16;

    // `all`: the others who went out on this sortie and are still in the lobby. `news(id)`: std::optional<Told>.
    template<class Ids, class News> void step(const Here& h, const Ids& all, News&& news, uint64_t ms) {
        const std::scoped_lock hold(lock);
        time = ms;
        for (auto& [id, p] : pilots) if (std::exchange(p.spoke, false)) p.heard = std::max<uint64_t>(ms, 1);   // also what came while this PC stood still
        if (!h.world && !lostAt) lostAt = std::max<uint64_t>(ms, 1);
        // The machine may be gone for a moment in the middle of a mission, and the world have another number after that: as long as the
        // script runs on, it is the same try. Nobody who flies is held again.
        const bool on = h.running && here.running && h.mission == here.mission;
        if (!on && (!h.world || h.mission != here.mission || h.load != here.load)) arrive(h, ms);
        if (h.world) lostAt = 0, counted = h.load;
        here = h;
        if (phase == Phase::none || !h.world) return tell(false);
        watchFilm(h, ms);
        crew |= phase == Phase::coming && !all.empty();
        // Whose world counts for this one. Once for each: a friend who starts again first is in his next world before this one is left.
        std::vector<uint64_t> missing;
        std::optional<uint64_t> gone;                          // somebody who does not wait any more, and whether that was the 30 s
        bool cut = false;
        std::map<uint64_t, Word::What> why;
        for (const uint64_t id : all) {
            auto& p = pilots[id];
            const std::optional<Told> f = news(id);
            const bool fresh = f && f->mission == h.mission && f->load && f->load != p.before;
            const bool same = fresh && p.told && p.mission == f->mission && p.load == f->load;   // his own packet speaks of the same world
            const bool there = fresh && (f->running || (same && p.flags & kBegun));
            if (there && !p.now) p.now = f->load;
            if (there) why[id] = Word::What::there;
            else if (f && f->mission == kGarage) why[id] = Word::What::garage;
            else if (f && f->mission == h.mission && f->past) why[id] = Word::What::past;
            else if (p.heard && ms - std::min(ms, p.heard) > kSilent) why[id] = Word::What::silent;
            else missing.push_back(id);
            if (same && p.flags & kGone && (!gone || p.flags & kCut)) gone = id, cut = p.flags & kCut;
        }
        if (phase == Phase::coming && begun(h, ms)) {
            phase = Phase::waiting;
            begunAt = ms;
            waited = missing;
            if (crew) {
                Word w{.what = Word::What::begun, .of = missing, .mission = h.mission, .start = h.start, .load = loadTook};
                const auto film = filmAt ? filmAt : ms;
                w.way = film - worldAt, w.seen = ms - film;
                say(std::move(w));
            }
        }
        if (phase == Phase::waiting) {
            const auto after = ms - begunAt;
            for (const auto id : waited) {
                if (std::find(missing.begin(), missing.end(), id) != missing.end() || told.contains(id)) continue;
                told.insert({id, true});
                const auto at = why.find(id);
                if (crew) say({.what = at == why.end() ? Word::What::left : at->second, .pilot = id, .after = after});
            }
            std::optional<Word> last;
            if (all.empty()) last = Word{.what = Word::What::nobody};
            else if (missing.empty() || (gone && !cut)) last = Word{.what = Word::What::all, .of = waited};   // he has heard of the last one first
            else if (gone) last = Word{.what = Word::What::with, .pilot = *gone, .of = missing};
            else if (after >= kLongest) last = Word{.what = Word::What::longest, .of = missing};
            if (last) {
                phase = Phase::over;
                overAt = ms;
                early = last->what == Word::What::with || last->what == Word::What::longest;
                last->after = after;
                if (crew) say(std::move(*last));
            }
        }
        if (phase == Phase::over) for (const uint64_t id : all) sameFilm(id, pilots[id]);
        tell(true);
    }
    // True from the moment the world is there until all are, or it has been long enough. Never again in the same try after that.
    [[nodiscard]] bool waits() const {
        const std::scoped_lock hold(lock);
        return crew && (phase == Phase::coming || phase == Phase::waiting);
    }
    // For all the others, when it is time for one.
    [[nodiscard]] std::optional<std::array<uint8_t, kSize>> packet() {
        const std::scoped_lock hold(lock);
        if (!serial || quiet || time < next) return {};
        next = time + (again ? kSoon : kEvery);
        if (again) --again;
        std::array<uint8_t, kSize> b{kStart, kVersion, own.flags, 0};
        std::memcpy(b.data() + 4, &own.mission, 4);
        std::memcpy(b.data() + 8, &own.load, 4);
        std::memcpy(b.data() + 12, &serial, 4);
        return b;
    }
    // Every packet of `id`, over a connection that proves it: it is there, whatever the packet is. True: it was one of these.
    bool hear(uint64_t id, std::span<const uint8_t> b) {
        const std::scoped_lock hold(lock);
        auto& p = pilots[id];
        const auto now = std::max<uint64_t>(time, 1);
        const bool late = p.heard && now - std::min(now, p.heard) > kSilent;
        p.spoke = true;
        if (b.size() != kSize || b[0] != kStart || b[1] != kVersion || b[2] > (kBegun | kGone | kFilm | kCut)) return false;
        int32_t mission{};
        uint32_t load{}, n{};
        std::memcpy(&mission, b.data() + 4, 4);
        std::memcpy(&load, b.data() + 8, 4);
        std::memcpy(&n, b.data() + 12, 4);
        if (mission < 0 || !load) return false;
        // Overtaken on the way. After a silence every number is good: that program may have been started again.
        if (p.told && !late && int32_t(n - p.serial) < 0) return true;
        const bool was = p.told && p.load == load && p.flags & kFilm, is = b[2] & kFilm;
        if (is && !was) p.filmAt = now, p.filmEnd = 0;
        if (was && !is) p.filmEnd = now;
        p.told = true, p.mission = mission, p.load = load, p.serial = n, p.flags = b[2];
        return true;
    }
    // What happened since the last call, for the log.
    [[nodiscard]] std::vector<Word> said() { const std::scoped_lock hold(lock); return std::exchange(words, {}); }

private:
    static constexpr uint8_t kBegun = 1, kGone = 2, kFilm = 4, kCut = 8;   // kCut: gone without somebody, after the 30 s
    enum class Phase : uint8_t { none, coming, waiting, over };
    struct Pilot {
        uint32_t before{}, now{};                              // his world that counted for the own last try, and the one that does for this
        uint64_t heard{};
        bool spoke{};                                          // since the last step()
        bool told{};                                           // the rest is from his packets
        int32_t mission{};
        uint32_t load{}, serial{};
        uint8_t flags{};
        uint64_t filmAt{}, filmEnd{}, paired{};                // paired: the own film's end this one's has been held against
    };
    struct Own { int32_t mission{}; uint32_t load{}; uint8_t flags{}; bool operator==(const Own&) const = default; };

    // Another world, or none. The number of the mission changes while the old world is still there: that is not yet the next one.
    void arrive(const Here& h, uint64_t ms) {
        phase = Phase::none;
        if (h.world && h.load != counted) {
            counted = h.load;
            loadTook = lostAt ? ms - lostAt : 0;
            for (auto& [id, p] : pilots) if (p.now) p.before = std::exchange(p.now, 0u);
            if (h.mission > 0 && h.mission != kGarage) phase = Phase::coming;
        }
        crew = false;
        worldAt = ms;
        filmAt = freeAt = filmEnd = begunAt = overAt = 0;
        onFilm = false;
        waited.clear();
        told.clear();
    }
    void watchFilm(const Here& h, uint64_t ms) {
        if (h.film && !filmAt) filmAt = ms;
        if (onFilm && !h.film) filmEnd = phase == Phase::over && filmOn > overAt ? ms : 0;
        if (h.film && !onFilm) filmOn = ms;
        onFilm = h.film;
        if (!h.controls) freeAt = 0;
        else if (!freeAt) freeAt = ms;
    }
    [[nodiscard]] bool begun(const Here& h, uint64_t ms) const {
        return h.running || (freeAt && ms - freeAt >= (filmAt ? kAfterFilm : kNoFilm));
    }
    // A film of the middle of a mission has ended here and there: how far apart.
    void sameFilm(uint64_t id, Pilot& p) {
        if (!filmEnd || !p.filmEnd || p.filmAt <= overAt || p.paired == filmEnd) return;
        const auto apart = int64_t(p.filmEnd) - int64_t(filmEnd);
        if (apart > int64_t(kApart) || apart < -int64_t(kApart)) return;
        p.paired = filmEnd;
        p.filmEnd = 0;
        say({.what = Word::What::film, .pilot = id, .apart = apart, .mission = here.mission});
    }
    void say(Word w) { if (words.size() < 64) words.push_back(std::move(w)); }
    void tell(bool there) {
        quiet = !there;
        if (!there) return;
        const Own is{here.mission, here.load, uint8_t((phase != Phase::coming ? kBegun : 0) | (phase == Phase::over ? kGone | (early ? kCut : 0) : 0) | (here.film ? kFilm : 0))};
        if (is == own && serial) return;
        own = is;
        ++serial;
        again = 3;                                             // one of them may get lost on the way
        next = 0;
    }

    mutable std::mutex lock;
    Here here;
    Phase phase{};
    bool crew{}, onFilm{}, early{}, quiet{true};
    uint32_t counted{}, serial{};
    unsigned again{};
    Own own;
    uint64_t time{}, next{}, lostAt{}, loadTook{}, worldAt{}, filmAt{}, filmOn{}, filmEnd{}, freeAt{}, begunAt{}, overAt{};
    std::map<uint64_t, Pilot> pilots;
    std::vector<uint64_t> waited;
    std::map<uint64_t, bool> told;                             // of those waited for: the log has them
    std::vector<Word> words;
};
}  // namespace ac6::coopwait
