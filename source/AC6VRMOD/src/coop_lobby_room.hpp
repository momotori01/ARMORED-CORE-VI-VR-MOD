#pragma once
// The lobby of a co-op game (AC6仕様.txt 325-331): who is in it, who is READY, when it goes out, and that everybody
// is in it again afterwards. No Steam, no game memory, no drawing: all of that comes in through Link, so two to four
// whole lobbies run in one test. The Steam side is coop_squad_steam.hpp, the screen coop_lobby_screen.hpp.
//
// The host decides everything. It sends one table (Table) to everybody, whole, again and again; every guest sends its
// word (Word): READY or not, and where it is. A packet may be lost or late, the next one says the same, and an older
// one never wins. So nothing here depends on a single packet or on an order.
//
//  - READY belongs to a plan. The host makes a new plan when it chooses a mission and when a sortie is over, and so
//    everybody's READY is off. The own one also goes off with another AC, and as soon as the pilot leaves the menu of
//    the garage: nobody is sent out of the assembly or of AC TEST.
//  - The lobby is the same one at the title, in the garage and in a mission. A new save has no garage before its first
//    mission is won: whoever is at the title or alone in that mission may be READY for it, too, and stays READY on the way
//    from the one to the other. The count begins when all of them are in it, and it begins again for them
//    (coop_first.hpp). With somebody like that in the lobby it is the mission of a host who has chosen none.
//  - Everybody READY, the host too, and two at least: three seconds, then out. Whoever takes READY back, leaves or
//    comes in meanwhile stops it.
//  - The host says whether the enemies are made for the number of pilots. That belongs to the plan, too: another
//    choice puts everybody's READY off, and what was chosen at the sortie stays until its end.
//  - The host's own game goes first. Only when it has really taken the mission do the others hear of it.
//  - The crew of a sortie is part of the table, so all PCs count the same pilots.
//  - Who is in the Steam room and not a friend of the host gets no seat, is not counted and holds nobody up.
#include "coop_lobby_voice.hpp"
#include "coop_sortie_native.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace ac6::lobby {
using Id = uint64_t;
using Bytes = std::span<const uint8_t>;
inline constexpr unsigned kMost = 4;
inline constexpr uint8_t kTable = 0x20, kWord = 0x21;          // first bytes on the wire; the others: coop_squad_steam.hpp
// Garage: another screen than its menu. The last three without a garage: at the title, alone in the first mission, and there
// while it loads or shows a film.
enum class Place : uint8_t { Menu, Garage, Test, Mission, Title, Own, Busy };
[[nodiscard]] constexpr bool early(Place p) noexcept { return p >= Place::Title; }
// DIFFICULTY SCALING, by the number of pilots: as alone, more and stronger enemies, only stronger ones. On the wire and in the file.
enum class Scale : uint8_t { Off, Add, Strengthen };
enum class Phase : uint8_t { Gather, Count, Out };
enum class Role : uint8_t { None, Opening, Host, Entering, Guest };
// What the chosen mission is in a pilot's own save. Next: open and not done, so winning it moves the story on there, too.
enum class Stand : uint8_t { Unknown, Locked, Next, Done };
enum class Enter : uint8_t { In, Full, Gone, Failed };
enum class Mark : uint8_t { Unknown, Ours, Other };            // whose room it is: of this version of the mod, of another one
enum class Note : uint8_t {
    None, Opening, OpenFailed, Entering, EnterFailed, Full, Gone, OutNow, OtherVersion, GuestVersion, HostLeft, CutOff, Sortie,
    SortieFailed, Invited, InviteFailed, Barred, Scaled, HostLost
};

// The own AC as it stands in the garage. `print` changes with every change of it.
struct Gear {
    uint64_t print{};
    std::array<int32_t, 12> ids{};                             // cooppartner::Parts
    bool operator==(const Gear&) const = default;
};
struct Offer {                                                 // a lobby this pilot could enter
    Id room{}, host{};
    unsigned pilots{};
    int32_t mission{};
    bool out{}, invited{};
    Mark mark{Mark::Unknown};
    bool operator==(const Offer&) const = default;
};
struct Friend { Id id{}; std::wstring name; };

struct Link {
    using Where = coopsortie::Where;
    virtual ~Link() = default;
    virtual bool open() = 0;                                   // ask for a room of four for friends; answered by Room::opened()
    virtual bool enter(Id room) = 0;                           // answered by Room::entered()
    virtual void leave(Id room) = 0;
    virtual Mark mark(Id room) = 0;                            // of a room this PC is in
    virtual Id owner(Id room) = 0;
    virtual std::vector<Id> inside(Id room) = 0;               // everybody in the Steam room, this PC too
    virtual bool isFriend(Id pilot) = 0;
    virtual bool linked(Id room, Id peer) = 0;                 // is there a way to that PC? Asking builds one.
    virtual bool online() { return true; }                     // does Steam itself still have this PC on its line?
    virtual bool foreign(Id) { return false; }                 // that PC has another version of the mod
    virtual bool send(Id peer, Bytes bytes) = 0;               // may get lost
    // The host: what friends read outside. While the lobby is out nobody can come in.
    virtual void sign(Id room, unsigned pilots, int32_t mission, bool out) = 0;
    virtual std::vector<Offer> offers(bool all) = 0;           // where this pilot was invited to; `all`: every lobby of a friend, too
    virtual std::optional<Id> called() { return std::nullopt; } // "join" was pressed in Steam's own window: that room, once
    virtual std::vector<Friend> friends() = 0;                 // who can be invited now
    virtual bool invite(Id room, Id pilot) = 0;
    virtual std::wstring name(Id pilot) = 0;
    virtual std::optional<Gear> gear() = 0;
    // This PC's game: out of the garage to a mission (coop_sortie_native.hpp).
    virtual bool start(int32_t mission) = 0;                   // false: not now, or not with this game
    virtual Where where() = 0;
    virtual Stand stand(int32_t) { return Stand::Unknown; }    // of a mission in this pilot's own save
};

namespace wire {
template<class T> void put(std::span<uint8_t> b, size_t at, T v) { std::memcpy(b.data() + at, &v, sizeof(v)); }
template<class T> [[nodiscard]] T get(Bytes b, size_t at) { T v; std::memcpy(&v, b.data() + at, sizeof(v)); return v; }
}
struct Seat {
    Id id{};
    bool ready{}, linked{}, silent{}, crew{};                  // silent: nothing heard for a while; crew: of the last sortie
    Place place{};
    Stand stand{};
    bool operator==(const Seat&) const = default;
};
struct Table {
    static constexpr size_t kSeat = 10, kSize = 40 + kMost * kSeat;
    Id room{};
    uint64_t turn{};                                           // of the sender's clock, always higher
    uint32_t plan{}, sortie{};
    int32_t mission{};
    Phase phase{};
    uint8_t left{};                                            // tenths of a second until the sortie
    std::vector<Seat> seats;                                   // the host first
    uint16_t gone{};                                           // Out: tenths of a second since the host's game was sent
    uint8_t party{};                                           // Out: how many went, whoever leaves meanwhile
    Scale scale{Scale::Add};                                   // what the enemies are made for
    [[nodiscard]] std::array<uint8_t, kSize> bytes() const {
        std::array<uint8_t, kSize> b{kTable, uint8_t(phase), left, uint8_t(seats.size())};
        wire::put(b, 4, gone); b[6] = party; b[7] = uint8_t(scale);
        wire::put(b, 8, room); wire::put(b, 16, turn); wire::put(b, 24, plan); wire::put(b, 28, sortie); wire::put(b, 32, mission);
        for (size_t i = 0; i < seats.size() && i < kMost; ++i) {
            const auto& s = seats[i];
            wire::put(b, 40 + i * kSeat, s.id);
            b[48 + i * kSeat] = uint8_t(int(s.ready) | int(s.linked) << 1 | int(s.silent) << 2 | int(s.crew) << 3 | int(s.stand) << 6);
            b[49 + i * kSeat] = uint8_t(s.place);
        }
        return b;
    }
    [[nodiscard]] static std::optional<Table> read(Bytes b) {
        if (b.size() != kSize || b[0] != kTable || b[1] > uint8_t(Phase::Out) || !b[3] || b[3] > kMost || b[6] > kMost || b[7] > uint8_t(Scale::Strengthen)) return {};
        Table t{wire::get<Id>(b, 8), wire::get<uint64_t>(b, 16), wire::get<uint32_t>(b, 24), wire::get<uint32_t>(b, 28), wire::get<int32_t>(b, 32), Phase(b[1]), b[2], {}, wire::get<uint16_t>(b, 4), b[6]};
        t.scale = Scale(b[7]);
        for (size_t i = 0; i < b[3]; ++i) {
            const Id id = wire::get<Id>(b, 40 + i * kSeat);
            const uint8_t f = b[48 + i * kSeat], where = b[49 + i * kSeat];
            if (!id || where > uint8_t(Place::Busy) || std::any_of(t.seats.begin(), t.seats.end(), [&](const Seat& s) { return s.id == id; })) return {};
            t.seats.push_back({id, (f & 1) != 0, (f & 2) != 0, (f & 4) != 0, (f & 8) != 0, Place(where), Stand(f >> 6)});
        }
        return t;
    }
};
struct Word {
    static constexpr size_t kSize = 28;
    Id room{};
    uint64_t turn{};
    uint32_t plan{};                                           // READY for this plan, 0 = not ready
    Place place{};
    Stand stand{};                                             // of the mission in the table that was heard last
    [[nodiscard]] std::array<uint8_t, kSize> bytes() const {
        std::array<uint8_t, kSize> b{kWord, uint8_t(place), uint8_t(stand)};
        wire::put(b, 8, room); wire::put(b, 16, turn); wire::put(b, 24, plan);
        return b;
    }
    [[nodiscard]] static std::optional<Word> read(Bytes b) {
        if (b.size() != kSize || b[0] != kWord || b[1] > uint8_t(Place::Busy) || b[2] > uint8_t(Stand::Done)) return {};
        return Word{wire::get<Id>(b, 8), wire::get<uint64_t>(b, 16), wire::get<uint32_t>(b, 24), Place(b[1]), Stand(b[2])};
    }
};

// How loud somebody is, in steps of a tenth.
struct Sound {
    static constexpr int kTop = 20, kPlain = 10;
    int steps{kPlain};
    bool muted{};
    bool operator==(const Sound&) const = default;
};

class Room {
public:
    static constexpr uint64_t kCount = 3000;                   // everybody READY: so long until the sortie
    Room(Id pilot, Link& platform) : self(pilot), link(platform) {}
    ~Room() { (void)leave(); }
    Room(const Room&) = delete;
    Room& operator=(const Room&) = delete;

    // ------------------------------------------------------------- what the pilot does
    bool open() {
        if (role != Role::None) return false;
        if (!link.open()) { tell(Note::OpenFailed); return false; }
        role = Role::Opening;
        deadline = now + kWait;
        tell(Note::Opening);
        return true;
    }
    bool join(const Offer& o) {
        if (role != Role::None || !o.room) return false;
        if (o.mark == Mark::Other) { tell(Note::OtherVersion, o.host); return false; }
        if (o.out) { tell(Note::OutNow, o.host); return false; }
        if (o.pilots >= kMost) { tell(Note::Full, o.host); return false; }
        if (!link.enter(o.room)) { tell(Note::EnterFailed, o.host); return false; }
        role = Role::Entering;
        room = o.room;
        deadline = now + kWait;
        tell(Note::Entering, o.host);
        return true;
    }
    bool leave() {
        const auto was = std::exchange(role, Role::None);
        const Id from = std::exchange(room, 0);
        table = {};
        words.clear();
        joined.clear();
        host = 0;
        mine = 0;
        offAt = 0;
        going = 0;
        launching = heard = admitted = given = seenOut = false;
        if (flying) flying = kGone;                            // the numbers of the next lobby begin with 1 again
        signedAs = {};
        if (from) link.leave(from);
        return was != Role::None;
    }
    // Only the host has a mission to choose. The same one again is no other plan.
    bool mission(int32_t id) {
        if (role != Role::Host || id <= 0 || launching || table.phase == Phase::Out) return false;
        tell(Note::None);
        given = false;
        if (id != table.mission) { table.mission = id; another(); }
        return true;
    }
    // The host's choice, also before there is a lobby: then it is what the next one begins with.
    bool scale(Scale to) {
        if (role == Role::Entering || role == Role::Guest || launching || table.phase == Phase::Out) return false;
        if (to == wishes) return true;
        wishes = to;
        if (role == Role::Host) { tell(Note::None); table.scale = to; another(); }
        return true;
    }
    [[nodiscard]] bool canReady() const {
        // At the title there is no AC to look at yet, and only one mission to go to.
        const bool can = early(here) ? table.mission == coopsortie::kFirstMission : worn && here == Place::Menu;
        return (role == Role::Host || (role == Role::Guest && heard)) && table.mission && can && !launching && !going &&
               table.phase != Phase::Out;
    }
    bool ready() {
        if (!canReady()) return false;
        tell(Note::None);
        if (isReady()) unready();
        else { mine = table.plan; offAt = 0; nextSend = 0; }
        return true;
    }
    bool invite(const Friend& f) {
        const bool sent = role == Role::Host && link.invite(room, f.id);
        tell(sent ? Note::Invited : Note::InviteFailed, f.id);
        return sent;
    }
    void barred() { if (role != Role::None) tell(Note::Barred); }  // a sortie of the game's own menu was pressed
    void louder(Id pilot, int steps) { auto& s = sounds[pilot]; s.steps = std::clamp(s.steps + steps, 0, Sound::kTop); }
    void mute(Id pilot) { auto& s = sounds[pilot]; s.muted = !s.muted; }
    void sound(Id pilot, Sound s) { s.steps = std::clamp(s.steps, 0, Sound::kTop); sounds[pilot] = s; }
    void quiet() { tell(Note::None); }

    // ------------------------------------------------------------- answers and packets
    void opened(Id made) {
        if (role != Role::Opening) { if (made) link.leave(made); return; }
        if (!made) { lost(Note::OpenFailed); return; }
        role = Role::Host;
        room = made;
        host = self;
        table = {};
        table.room = room;
        table.scale = wishes;
        another();
        tell(Note::None);
    }
    void entered(Id into, Enter result) {
        if (role != Role::Entering || into != room) { if (result == Enter::In && into != room) link.leave(into); return; }
        if (result == Enter::In) { host = link.owner(room); admitted = true; return; }
        room = 0;                                              // never been in
        lost(result == Enter::Full ? Note::Full : result == Enter::Gone ? Note::Gone : Note::EnterFailed);
    }
    void hear(Id from, Bytes bytes) {
        if (bytes.empty()) return;
        if (role == Role::Guest && from == host && bytes[0] == kTable) {
            auto t = Table::read(bytes);
            if (!t || t->room != room || (heard && t->turn <= table.turn) || t->seats[0].id != host) return;
            if (std::none_of(t->seats.begin(), t->seats.end(), [&](const Seat& s) { return s.id == self; })) {
                if (t->seats.size() == kMost) lost(Note::Full);  // four were quicker
                return;
            }
            const bool other = heard && t->scale != table.scale;
            table = std::move(*t);
            if (!heard) tell(Note::None);
            else if (other && table.phase != Phase::Out) tell(Note::Scaled);   // why the lamps are out
            heard = true;
            heardAt = now;
        }
        if (role == Role::Host && bytes[0] == kWord) {
            const auto w = Word::read(bytes);
            if (!w || w->room != room) return;
            auto& known = words[from];
            if (known.word.turn < w->turn) known = {*w, now};
            if (const auto it = spoke.find(from); it != spoke.end()) it->second = now;
        }
    }

    // ------------------------------------------------------------- once per presented frame
    // `menu`: the menu of the garage is open, no other screen of it. `list`: one of the game's own lists (missions,
    // replays ...) is open over it: whoever chooses there is not READY, and enters no lobby.
    void tick(uint64_t ms, bool menu, bool list = false) {
        now = ms;
        using W = Link::Where;
        const auto at = link.where();
        if (at != W::Title) titleAt = 0; else if (!titleAt) titleAt = now;
        // Who goes to the title in the middle of a sortie is not on it any more, as with the garage.
        if (flying && (at == W::Garage || (titleAt && now - titleAt >= kLeft))) {
            flying = 0; flock.clear(); party = 0; rootless = false;
            if (parted && role == Role::Guest) lost(Note::HostLost);
        }
        if (at == W::Garage && menu) menuAt = now;
        here = (flying && !stranded()) || going || launching ? Place::Mission :
               at == W::Title ? Place::Title : at == W::Own ? Place::Own : at == W::Busy ? Place::Busy : at != W::Garage ? Place::Test :
               menuAt && now - menuAt < kAside ? Place::Menu : Place::Garage;
        // The AC of a new save is there with its first mission, and that is no other one than before.
        if (const auto gear = link.gear(); gear && gear != worn) { worn = gear; ++revision; if (!early(here)) unready(); }
        if (!list) clearAt = now;
        const bool before = std::exchange(ahead, early(here));
        if ((ahead ? !before : before || here != Place::Menu || now - clearAt >= kAside) && !launching) unready();
        switch (role) {
        case Role::None:
            if ((menu && !list) || ahead) if (const auto id = link.called()) (void)join({*id, 0, 1, 0, false, true, Mark::Unknown});
            break;
        case Role::Opening: if (now > deadline) lost(Note::OpenFailed); break;
        case Role::Host: lead(); break;
        case Role::Entering: arrive(); break;
        case Role::Guest: follow(menu); break;
        }
    }

    // ------------------------------------------------------------- what the rest of the add-on asks
    [[nodiscard]] Role is() const noexcept { return role; }
    [[nodiscard]] bool in() const noexcept { return role == Role::Host || (role == Role::Guest && heard); }
    [[nodiscard]] Id roomId() const noexcept { return room; }
    [[nodiscard]] Id pilot() const noexcept { return self; }
    [[nodiscard]] const Table& table_() const noexcept { return table; }
    [[nodiscard]] Note note() const noexcept { return said; }
    [[nodiscard]] Id about() const noexcept { return saidOf; }
    [[nodiscard]] Place place() const noexcept { return here; }
    [[nodiscard]] bool isReady() const noexcept { return mine && mine == table.plan; }
    [[nodiscard]] Sound sound(Id pilot) const { const auto it = sounds.find(pilot); return it == sounds.end() ? Sound{} : it->second; }
    [[nodiscard]] Id fitting() const noexcept { return revision; }
    [[nodiscard]] const std::optional<Gear>& wearing() const noexcept { return worn; }
    // The seats as this PC shows them: the own line is what this pilot has just pressed, not what the host knows.
    [[nodiscard]] std::vector<Seat> seats() const {
        if (!in()) return {};
        auto all = table.seats;
        for (auto& s : all) if (s.id == self) { s.ready = isReady(); s.place = here; s.linked = true; s.silent = false; }
        return all;
    }
    // Everybody else in the lobby.
    [[nodiscard]] std::vector<Id> members() const {
        std::vector<Id> all;
        if (in()) for (const auto& s : table.seats) if (s.id != self) all.push_back(s.id);
        return all;
    }
    // The others who went out on the sortie the own game is in, and are still in the lobby. Empty in the garage, in
    // the own AC TEST and in a mission of one's own.
    [[nodiscard]] std::vector<Id> flight() const {
        std::vector<Id> all;
        if (flying && room) for (const Id id : members()) if (std::find(flock.begin(), flock.end(), id) != flock.end()) all.push_back(id);
        return all;
    }
    // Which of those on the sortie this pilot is, by the seats of the lobby: the host is 0. The same count on every PC.
    [[nodiscard]] unsigned order() const noexcept {
        unsigned before = 0;
        if (flying && in()) for (const auto& s : table.seats) {
            if (s.id == self) return before;
            before += std::find(flock.begin(), flock.end(), s.id) != flock.end();
        }
        return 0;
    }
    // How many went out together, this one too. Stays the same until the own game is back, whoever leaves meanwhile.
    [[nodiscard]] unsigned crew() const noexcept { return flying ? party : 0; }
    // For how many the enemies of this sortie are made: 1 = as for a pilot alone, 0 = not on a sortie of the lobby.
    [[nodiscard]] unsigned difficulty() const noexcept { return flying ? (scaled == Scale::Off ? 1 : party) : 0; }
    // And then: only stronger, not more of them. The same on all PCs, and until the own game is back, like that number.
    [[nodiscard]] bool onlyStronger() const noexcept { return flying && scaled == Scale::Strengthen; }
    // On a sortie that began in the first mission itself: there is no garage to go home to yet (coop_home.hpp).
    [[nodiscard]] bool homeless() const noexcept { return flying && rootless; }
    // Still on the sortie of a lobby that is left, and in another one: its host is nobody to follow yet.
    [[nodiscard]] bool elsewhere() const noexcept { return flying == kGone && in(); }
    // What this pilot has chosen as a host, for the next time.
    [[nodiscard]] Scale wantsScale() const noexcept { return wishes; }
    [[nodiscard]] LobbyVoice voice() const {
        LobbyVoice v;
        if (!in()) return v;
        const auto where = [](Place p) {
            return p == Place::Mission ? LobbyVoice::Place::Mission : p == Place::Test || p == Place::Own || p == Place::Busy ? LobbyVoice::Place::Test : LobbyVoice::Place::Garage;
        };
        const auto own = sound(self);
        v.self = self;
        v.room = room;
        v.send = own.steps / float(Sound::kPlain);
        v.sendMuted = own.muted;
        v.place = where(here);
        // Of the sortie this PC is in. The host may be back already and have chosen the next one.
        v.mission = here != Place::Mission ? 0 : flying || going ? flown : table.mission;
        // Somebody of the own sortie stays also when the way to that PC is gone for a moment.
        const auto along = [&](Id id) { return flying && std::find(flock.begin(), flock.end(), id) != flock.end(); };
        for (const auto& s : table.seats) if (s.id != self && (s.linked || along(s.id)) && v.count < v.others.size()) {
            const auto a = sound(s.id);
            v.others[v.count++] = {s.id, a.steps / float(Sound::kPlain), a.muted, where(s.place)};
        }
        return v;
    }

private:
    static constexpr uint64_t kWait = 20000;                   // for an answer of Steam or of the host
    static constexpr uint64_t kFollow = 60000;                 // for a guest to get back to the menu and go after the host
    static constexpr uint64_t kAside = 700;                    // the menu may be gone, or a list there, for a moment
    static constexpr uint64_t kLeft = 3000;                    // at the title so long: the sortie is over for this pilot
    static constexpr uint32_t kGone = ~0u;                     // of a sortie whose lobby is left
    static constexpr uint64_t kCut = 15000, kLoads = 45000;    // as long as the guests wait for the host: coophome::kWait, Watch::kBusy
    static constexpr uint64_t kSame = 3000;                    // the last words of all before a cut line are not further apart
    static constexpr uint64_t kSilent = 5000, kDropped = 20000, kEvery = 250;
    static constexpr uint64_t kGoes = 3000;                    // Steam tells of a host who leaves within this
    static constexpr uint64_t kQuiet = 1000;                   // four tables are missing: what the host said last may be old
    struct Known { Word word; uint64_t at{}; };
    const Id self;
    Link& link;
    Role role{};
    Id room{}, host{};
    Table table;
    std::map<Id, Known> words;                                 // host: what the guests said last
    std::map<Id, uint64_t> joined;                             // host: who is in the room, since when
    std::map<Id, Sound> sounds;                                // stays when somebody leaves and comes again
    std::optional<Gear> worn;
    Id revision{}, saidOf{}, warned{};
    uint64_t now{}, deadline{}, menuAt{}, clearAt{}, nextSend{}, since{}, heardAt{}, turn{}, sent{};
    uint64_t offAt{};                                          // when the own READY went off last, 0: it is on
    bool offAlone{};                                           // and the host could not hear it
    std::map<Id, uint64_t> spoke;                              // host: when each of the own sortie was heard last
    bool severed{};                                            // host: the own line was cut on the sortie: cut()
    bool offline{};                                            // Steam had no line while nobody was heard
    bool parted{};                                             // home without the host: part()
    uint32_t mine{}, plans{}, flying{}, seen{};
    uint64_t titleAt{};                                        // since when at the title, 0: not there
    bool ahead{};                                              // early(here) of the frame before
    bool rootless{};                                           // the own sortie began in the first mission, not in the garage
    bool given{};                                              // host: the mission is there for the new saves, nobody has chosen it
    bool seenOut{};                                            // host: somebody has been seen on the sortie since it began
    int32_t going{};                                           // guest: the host has gone there, the own game not yet
    int32_t flown{};                                           // the mission of the own sortie
    std::vector<Id> flock;
    unsigned party{};
    bool launching{}, asked{}, heard{}, admitted{};            // admitted: Steam has said that this PC is in the room
    Scale wishes{Scale::Add}, scaled{Scale::Add};              // the own choice; that of the sortie this PC is in
    Place here{};
    Stand standing{};
    int32_t stood{};
    uint64_t standAt{};
    Note said{};
    std::tuple<unsigned, int32_t, bool> signedAs{};

    void tell(Note n, Id of = 0) { said = n; saidOf = of; }
    void lost(Note why) { const Id of = host != self ? host : 0; (void)leave(); tell(why, of); }
    // The own save is asked four times a second at most, and at once for another mission.
    [[nodiscard]] Stand stands() {
        if (table.mission != stood || now >= standAt) { stood = table.mission; standAt = now + kEvery; standing = stood ? link.stand(stood) : Stand::Unknown; }
        return standing;
    }
    void another() { table.plan = ++plans; mine = 0; since = 0; table.left = 0; nextSend = 0; }
    // This pilot flies on in the first mission, and the sortie of the lobby is over, or its lobby is left. Without a garage he
    // is not sent home, and may be READY again where he is.
    [[nodiscard]] bool stranded() const noexcept {
        if (!flying || !rootless) return false;
        return role == Role::Host ? !launching && table.phase != Phase::Out :
               role != Role::Guest || !heard || table.phase != Phase::Out || table.sortie != flying;
    }
    // Has the own game left for the sortie? Not while it still stands where it was asked.
    [[nodiscard]] static constexpr bool left(Link::Where at) noexcept { return at == Link::Where::Away || at == Link::Where::Busy; }
    void unready() {
        if (isReady()) { offAt = now; offAlone = role == Role::Guest && now - heardAt > kQuiet; nextSend = 0; }
        mine = 0;
    }
    [[nodiscard]] uint64_t stamp() { return turn = std::max(turn + 1, now); }

    // --------------------------------------------------------------- host
    void lead() {
        const auto here_ = link.inside(room);
        if (link.owner(room) != self || std::find(here_.begin(), here_.end(), self) == here_.end() || alone(here_)) {
            severed = flying && flying != kGone;
            lost(Note::CutOff);
            return;
        }
        sit(here_);
        if (table.phase == Phase::Out && (!flying || (rootless && deserted()))) { table.phase = Phase::Gather; another(); }
        first();
        const auto before = std::pair(table.phase, table.left);
        if (launching) launch();
        else if (table.phase != Phase::Out) {
            if (!everybody()) { table.phase = Phase::Gather; table.left = 0; }
            else if (table.phase == Phase::Gather) { table.phase = Phase::Count; since = now; }
            if (table.phase == Phase::Count) {
                const auto gone = now - since;
                table.left = gone < kCount ? uint8_t((kCount - gone + 99) / 100) : 0;
                if (gone >= kCount) depart();
            }
        }
        if (before != std::pair(table.phase, table.left)) nextSend = 0;
        const std::tuple sign{unsigned(table.seats.size()), table.mission, table.phase == Phase::Out};
        if (signedAs != sign) { signedAs = sign; link.sign(room, std::get<0>(sign), std::get<1>(sign), std::get<2>(sign)); }
        if (now < nextSend) return;
        nextSend = now + kEvery;
        table.gone = table.phase == Phase::Out ? uint16_t(std::min<uint64_t>((now - sent) / 100, 65535)) : uint16_t{};
        table.turn = stamp();
        const auto b = table.bytes();
        for (const Id id : here_) if (id != self && link.isFriend(id)) (void)link.send(id, b);  // a fifth reads that it is full
    }
    // A host without a garage cannot come home before the mission is won. Are all who went with him home, or gone?
    [[nodiscard]] bool deserted() {
        const auto out = [&](const Seat& s) { return s.id != self && s.crew && s.place == Place::Mission; };
        seenOut |= std::any_of(table.seats.begin(), table.seats.end(), out);
        return (seenOut || now - sent >= kFollow) && std::none_of(table.seats.begin(), table.seats.end(), out);
    }
    // Pilots with a new save can only go to the first mission. It is the lobby's while the host is one of them, or has chosen
    // none; and what came like that goes like that.
    void first() {
        if (launching || table.phase == Phase::Out) return;
        const bool own = early(here), any = std::any_of(table.seats.begin(), table.seats.end(), [&](const Seat& s) { return early(s.place); });
        if (table.mission != coopsortie::kFirstMission ? own || (any && !table.mission) : false) { table.mission = coopsortie::kFirstMission; given = true; another(); }
        else if (given && !any && table.mission == coopsortie::kFirstMission) { table.mission = 0; given = false; another(); }
    }
    // The seats: the host, then the friends in the order they came.
    void sit(const std::vector<Id>& inside) {
        const auto there = [&](Id id) { return std::find(inside.begin(), inside.end(), id) != inside.end(); };
        std::erase_if(joined, [&](const auto& j) { return !there(j.first); });
        std::erase_if(words, [&](const auto& w) { return !there(w.first); });
        auto was = table.seats;
        std::erase_if(was, [&](const Seat& s) { return s.id == self || !there(s.id) || link.foreign(s.id); });
        for (const Id id : inside) {
            if (id == self || !link.isFriend(id) || std::any_of(was.begin(), was.end(), [&](const Seat& s) { return s.id == id; })) continue;
            if (!link.foreign(id)) was.push_back({id});
            else if (warned != id) { warned = id; tell(Note::GuestVersion, id); }
        }
        Seat own{self};
        own.crew = !table.seats.empty() && table.seats.front().crew;  // the host is the first one, and stays in the crew
        was.insert(was.begin(), own);
        if (was.size() > kMost) was.resize(kMost);
        for (auto& s : was) {
            if (s.id == self) { s.linked = true; s.ready = isReady(); s.place = here; s.stand = stands(); continue; }
            joined.try_emplace(s.id, now);
            const bool way = link.linked(room, s.id);
            const auto w = words.find(s.id);
            const bool spoke = w != words.end();
            s.linked = way && spoke;
            s.silent = now - (spoke ? w->second.at : joined[s.id]) > kSilent;
            s.ready = s.linked && !s.silent && w->second.word.plan == table.plan;
            s.place = spoke ? w->second.word.place : Place::Garage;
            s.stand = spoke ? w->second.word.stand : Stand::Unknown;
        }
        if (was != table.seats) nextSend = std::min(nextSend, now);
        table.seats = std::move(was);
    }
    // Somebody whose PC has not answered for a long time does not hold up the others, and is not taken along.
    [[nodiscard]] bool counts(const Seat& s) const {
        if (s.id == self || !s.silent) return true;
        const auto w = words.find(s.id);
        const auto j = joined.find(s.id);
        return now - (w != words.end() ? w->second.at : j != joined.end() ? j->second : now) <= kDropped;
    }
    [[nodiscard]] bool everybody() const {
        unsigned n = 0;
        for (const auto& s : table.seats) if (counts(s)) { if (!s.ready || (early(s.place) && s.place != Place::Own)) return false; ++n; }
        return table.mission && n >= 2;
    }
    void depart() {
        const bool ground = early(here);
        launching = link.start(table.mission);
        if (launching) rootless = ground, seenOut = false;
        sent = now;
        deadline = now + kWait;
        tell(launching ? Note::Sortie : Note::SortieFailed);
        if (!launching) off();
        else for (auto& s : table.seats) s.crew = counts(s) && s.ready;
    }
    void off() { launching = false; table.phase = Phase::Gather; another(); tell(Note::SortieFailed); }
    void launch() {
        const auto at = link.where();
        if (at == Link::Where::Asked && now <= deadline) return;
        if (!left(at)) { off(); return; }
        launching = false;
        table.phase = Phase::Out;
        flying = ++table.sortie;
        table.party = uint8_t(std::count_if(table.seats.begin(), table.seats.end(), [](const Seat& s) { return s.crew; }));
        fly();
        tell(Note::None);
    }
    void fly() {
        parted = severed = offline = false;
        flock.clear();
        flown = table.mission;
        party = table.party;
        scaled = table.scale;
        for (const auto& s : table.seats) if (s.crew && s.id != self) flock.push_back(s.id);
        spoke.clear();
        if (role == Role::Host) for (const Id id : flock) spoke[id] = now;
    }
    // Of a host on a sortie: is it the own line that is cut? The guests go home for the silence of this PC (coop_home.hpp),
    // and it has to go as well. One friend who is not heard any more says nothing about it: his PC may have gone. Two and
    // more who all fall silent in the same moment do, and so does Steam, when it had no line itself in that time.
    [[nodiscard]] bool alone(const std::vector<Id>& inside) {
        if (!flying || flying == kGone) return false;
        uint64_t last = 0, first = now;
        for (const auto& [id, at] : spoke) last = std::max(last, at);
        // Who left while others were still heard has gone by himself.
        std::erase_if(spoke, [&](const auto& s) { return now - last < kSilent && std::find(inside.begin(), inside.end(), s.first) == inside.end(); });
        if (spoke.empty()) return false;
        bool way = false;
        for (const auto& [id, at] : spoke) first = std::min(first, at), way |= link.linked(room, id);
        offline = now - last >= kSilent && (offline || !link.online());
        return now - last >= (way ? kLoads : kCut) && (offline || (spoke.size() > 1 && last - first <= kSame));
    }
    void stay(Note why) { going = 0; asked = false; flock.clear(); party = 0; tell(why); }

    // -------------------------------------------------------------- guest
    void arrive() {
        if (now > deadline) { lost(Note::EnterFailed); return; }
        if (!host && admitted) host = link.owner(room);        // Steam let us in and did not know the owner in that moment
        if (!host) return;                                     // no answer yet
        const auto whose = link.mark(room);
        if (whose == Mark::Unknown) return;
        if (whose == Mark::Other || host == self || !link.isFriend(host)) {
            lost(whose == Mark::Other ? Note::OtherVersion : host == self ? Note::Gone : Note::EnterFailed);
            return;
        }
        role = Role::Guest;
        heard = false;
        seen = 0;
        deadline = now + kWait;
    }
    void follow(bool menu) {
        const auto all = link.inside(room);
        const bool here_ = std::find(all.begin(), all.end(), self) != all.end();
        // Without its host a lobby is over: nobody takes it over, everybody leaves it, and the next one is a new one. Who
        // presses LEAVE LOBBY was heard a moment ago; who was silent before has lost its line, or its game.
        if (!here_ || link.owner(room) != host) { lost(!here_ ? Note::CutOff : now - heardAt > kGoes ? Note::HostLost : Note::HostLeft); return; }
        // Everybody the host has let in gets a way of its own, for the voice and the movement.
        (void)link.linked(room, host);
        for (const Id id : members()) (void)link.linked(room, id);
        if (!heard && now > deadline) { lost(Note::EnterFailed); return; }
        if (heard) { stale(); after(menu); }
        if (now < nextSend) return;
        nextSend = now + kEvery;
        const auto b = Word{room, stamp(), isReady() ? mine : 0u, here, stands()}.bytes();
        (void)link.send(host, b);
    }
    // The host's last list, when nothing follows it: no count that stands still, and after a while no lamps of others.
    void stale() {
        const auto quiet = now - heardAt;
        if (table.phase == Phase::Count && quiet > kQuiet) { table.phase = Phase::Gather; table.left = 0; }
        if (quiet > kSilent) for (auto& s : table.seats) if (s.id != self) { s.ready = false; s.silent |= s.id == host; }
    }
    // After the host. From another screen of the garage only when the player is back at its menu: nothing that is
    // being built there is lost.
    void after(bool menu) {
        // The host is back, or out again, before this game has left: nobody goes after it alone.
        if (going && !asked && (table.phase != Phase::Out || table.sortie != seen)) stay(Note::None);
        if (!(going && asked) && table.phase == Phase::Out && table.sortie != seen) {
            seen = table.sortie;
            const auto me = std::find_if(table.seats.begin(), table.seats.end(), [&](const Seat& s) { return s.id == self; });
            // The minute counts from the host's own way out, however late this PC hears of it. READY that went off in
            // the moment the host left does not hold this one back; READY that went off before, or where the host could
            // not hear it, does: nobody is sent out who has said no.
            const uint64_t ago = table.gone * uint64_t{100}, left = now - std::min(now, ago);
            const bool willing = !offAt || (!offAlone && offAt + kQuiet >= left);
            if (me != table.seats.end() && me->crew && (!flying || early(here)) && willing && ago < kFollow) {
                rootless = early(here);
                going = table.mission; asked = false; deadline = now + kFollow - ago; fly();
            }
            else mine = 0;                                     // no lamp that means nothing until the host is back
        }
        if (!going) return;
        const auto at = link.where();
        if (asked && left(at)) { flying = seen; going = 0; tell(Note::None); return; }
        // Only on fresh news of the host.
        if (!asked && ((at == Link::Where::Garage && menu) || at == Link::Where::Own) && now - heardAt <= kQuiet && link.start(going)) {
            asked = true;
            deadline = now + kWait;                            // the game answers, however late it was asked
            tell(Note::Sortie);
            return;
        }
        if ((asked && (at == Link::Where::Garage || at == Link::Where::Own)) || now > deadline) stay(Note::SortieFailed);
    }
public:
    // Of a guest: ms since the host's last word. Its own packets, not Steam's word that the line stands.
    [[nodiscard]] uint64_t hostQuiet() const noexcept { return role == Role::Guest && heard ? now - heardAt : 0; }
    // Of a guest: is the host still on the sortie this one went out on, by its own last list? From the garage it says nothing else.
    [[nodiscard]] bool hostOut() const noexcept {
        return role != Role::Guest || !heard || (table.seats.front().place == Place::Mission && (!flying || table.sortie == flying));
    }
    // This PC was the host of the sortie it is still on, and lost its line: the squad is disbanded, and it goes home too.
    [[nodiscard]] bool cut() const noexcept { return flying && severed; }
    // This pilot comes home without the host (coop_home.hpp): not into its lobby.
    void part() noexcept { parted = flying != 0; }
    [[nodiscard]] bool hostSilent() const noexcept { return role == Role::Guest && heard && now - heardAt > kSilent; }
};
}  // namespace ac6::lobby
